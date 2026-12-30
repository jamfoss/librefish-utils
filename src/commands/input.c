/**
 * @file input.c
 * @brief Turns a JSON object - a fish, or an entry of a shared table (lure,
 *        bait, rod, family, genus) - into database rows, shared by add,
 *        import and modify.
 *
 * Collection and writing are separate steps: a command first collects
 * everything into an input_t (reporting any bad value), and only then
 * writes, inside one transaction. Every function here that can fail
 * reports its own error.
 *
 * What a fish's JSON holds, and where it goes:
 *   - its own fields                      -> columns of the fish row
 *   - "family", "genus" (names)           -> the family_id, genus_id columns,
 *                                            created when new
 *   - "baits", "lures", "rods" (names)    -> links to shared entries,
 *                                            created with only a name when new
 *   - "geo" (objects)                     -> its own rows in geo_areas
 *   - "thumbnail", "primary_photo",
 *     "photos"                            -> its own rows in images (images.c)
 */

#include <errno.h>
#include <limits.h>
#include <ctype.h>
#include <math.h>
#include "commands.h"

/** @brief Most fields one entry's JSON can set or clear. */
#define LIBREFISH_INPUT_MAX_FIELDS 64
/** @brief Most names in one list (baits, lures, rods). */
#define LIBREFISH_INPUT_MAX_NAMES  64
/** @brief Most geo areas that can be accepted. */
#define LIBREFISH_INPUT_MAX_GEO    100000

/**
 * @brief Everything collected from one entry's JSON, checked and converted,
 *        before anything is written. Filled by collect_json() or
 *        collect_entity(), written in one transaction afterwards.
 *        Never copied, it owns the heap block in geo.
 *
 * Collect everything, report the first problem, then write via the
 * collect_*() pair. Images load last so bad fields don't waste resources.
 */
typedef struct {
    resolved_field_t fields[LIBREFISH_INPUT_MAX_FIELDS]; /**< columns to set */
    int field_count; /**< the number of fields */

    char null_columns[LIBREFISH_INPUT_MAX_FIELDS]
                     [128]; /**< columns to set to NULL */
    int null_count; /**< the number of null_columns */

    char seen[LIBREFISH_INPUT_MAX_FIELDS]
             [128]; /**<names given so far (duplicates) */
    int seen_count; /**< the number of names in seen */

    /** The names to link, one list per linked shared table, at the same
     * index as librefish_db_entity_at(). A given list replaces the fish's
     * old links, an empty one (or null) removes them all */
    char links[LIBREFISH_TABLES_MAX][LIBREFISH_INPUT_MAX_NAMES]
              [LIBREFISH_NAME_MAX + 1];
    int link_count[LIBREFISH_TABLES_MAX]; /**< per linked table: how many names
                                           */
    bool links_given[LIBREFISH_TABLES_MAX]; /**< per linked table: a list was
                                               given (it replaces) */

    geo_area_t *geo; /**< geo areas to add */
    int geo_count; /**< the number of geo areas */
    int geo_capacity; /**< how many geo areas the memory block has room for */
    bool clear_geo; /**< remove the existing geo areas before adding */

    librefish_images_input_t images; /**< the images given */

    const cJSON *similar; /**< "similar_species" (a name, a list, or NULL) */
    bool similar_given; /**< it was given: it replaces the old ones */
} input_t;

/*
 * Structure:
 *      librefish_input_add_fish_json() / _update_fish_json() and equivalent
 *      _add/_update_entity_json()
 *          BEGIN
 *          collect_json(root) -> input_t   (check and convert every member)
 *              add_json() per-member ->
 *                  image key ->            (nothing read yet)
 *                      librefish_images_add_json()     (images.c) ->
 *                  baits/lures/rods ->
 *                      add_relation_json() ->
 *                          add_name() ->
 *                  geo ->
 *                      add_relation_json()
 *                          add_geo_json() ->
 *                  similar_species ->
 *                      kept as pointer into JSON (in->similar)
 *                  null (modify) ->
 *                      add_clear()         (column -> NULL, list -> emtpy)
 *                  a column ->
 *                      check_field_name() ->
 *                      resolve_json_value() ->
 *                 family/genus ->
 *                      resolve_lookup()    (create new family/genus)
 *              librefish_images_load()     (read image, decode base64)
 *
 *          STEP 2: write
 *              add:
 *                  librefish_db_add_fish(fields) ->
 *                  write_relations()
 *              modify:
 *                  write_relations() ->
 *                  librefish_db_update_fish(fields, nulls)
 *
 *          COMMIT
 *
 * Notes:
 *      input_t is everything that one entry's JSON needs, checked and
 *      converted into usable format:
 *      - columns to get and to clear
 *      - names to link, per linked table
 *      - geo areas
 *      - images
 *      - similar_species tracking
 *
 *      Images are loaded last in the sequence, so that 10 MB files aren't
 *      loaded for no reason, for example.
 *
 *
 * Sequence summary:
 *      collect_json() / collect_entity() -> run add_json() / add_entity_item()
 *
 *      add_json() / add_entity_item() -> Sends fish member to its handler
 *
 *      was_seen() ->           Track already seen keys to avoid duplicates
 *
 *      check_field_name() ->   Turn JSON key into a column and type
 *
 *      resolve_json_value() / _text_value() -> convert value to its column type
 *
 *      resolve_lookup() -> turn family/genus into its ID and create when new
 *
 *      add_relation_json() -> add_name() / add_geo_json() -> record names to
 *                              use with write_relations() later
 *
 *      add_clear() -> handles null on modify operations, columns are added
 *                              to null_columns so old links are removed
 *
 *      write_relations() -> writes a fish's lists after its row exists using
 *                              the fish's id. Every list is replace, not
 *                              merge: links, geo, similar_species, images
 *
 *   Add vs. Update Order:
 *      - add: fish row first (add_fish), then write_relations() since links
 *              required the new id returned from SQLite
 *      - update: write_relations() first, then update_fish() which always
 *              runs even with no column changes, so date_updated is set
 *              whenever anything about the fish changed
 *
 *      librefish_input_write_similar() clears its own rows, then adds
 *                              each name. It refuses a fish naming itself
 *                              (CHECK rule on db-side also rejects), and
 *                              the skip_missing parameter is only different
 *                              between import (true) and modify (false)
 *
 *  The entity versions (non-fish tables):
 *      librefish_input_add_entity_json() / _update_entity_json() both
 *      follow the same pattern for the shared tables but have no lists
 *      and no similar_species to handle.
 */

/*
 * ==================================================== Starting and ending
 */

/**
 * @brief Empties an input_t: every count 0, every flag false, every pointer
 *        NULL.
 * @param in The input to reset.
 * @par Callers
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: librefish_input_update_fish_json()
 */
static void input_init(input_t *in)
{
    memset(in, 0, sizeof(*in)); /* Every count 0, every flag false, NULLs */
}

/**
 * @brief Frees what an input_t owns (the loaded image data).
 * @param in The input; safe after input_init() even if nothing was loaded.
 * @par Callers
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: librefish_input_update_fish_json()
 */
static void input_free(input_t *in)
{
    librefish_images_free(&in->images);

    free(in->geo);
    in->geo = NULL;
    in->geo_count = 0;
    in->geo_capacity = 0;
}

/*
 * =============================== Input, validation and parsing (internal)
 */

/**
 * @brief Takes the next free column slot of an input and names it.
 * @param in     The input.
 * @param column The column the value is for.
 * @return The cleared slot, or NULL after reporting TOO_LARGE when all
 *         LIBREFISH_INPUT_MAX_FIELDS are used.
 * @par Callers
 *      input.c: add_entity_item(), input.c: add_json()
 */
static resolved_field_t *next_field(input_t *in, const char *column)
{
    if (in->field_count >= LIBREFISH_INPUT_MAX_FIELDS) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "too many fields provided (max %i)",
                        LIBREFISH_INPUT_MAX_FIELDS);
        return NULL;
    }

    resolved_field_t *f = &in->fields[in->field_count];
    memset(f, 0, sizeof(*f));
    snprintf(f->column, sizeof(f->column), "%s", column);
    in->field_count++;
    return f;
}

/* Adds a column to set to NULL, or reports an error when the list is full. */
/**
 * @brief Adds a column to set to NULL (a field given as null on modify).
 * @param in     The input.
 * @param column The column.
 * @return false after reporting TOO_LARGE when the list is full.
 * @par Callers
 *      input.c: add_clear(), input.c: add_entity_item()
 */
static bool add_null_column(input_t *in, const char *column)
{
    if (in->null_count >= LIBREFISH_INPUT_MAX_FIELDS) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "too many fields selected to clear (max %i)",
                        LIBREFISH_INPUT_MAX_FIELDS);
        return false;
    }

    snprintf(in->null_columns[in->null_count], sizeof(in->null_columns[0]),
             "%s", column);
    in->null_count++;
    return true;
}

/* Fields automatically managed by the program that the user can't modify */
/**
 * @brief Tells whether a field is set by the program only (date_added,
 *        date_updated), so the user may not give it.
 * @param key The field name.
 * @return true for an automatic field.
 * @par Callers
 *      input.c: add_clear(), input.c: check_field_name()
 */
static bool is_automatic_field(const char *key)
{
    return strcmp(key, "date_added") == 0 || strcmp(key, "date_updated") == 0;
}

/* Track fields that have already been seen and are not repeatable, and
 * specifically returns true on problematic situations. For example,
 * if one field was specified multiple times resulting in duplication */
/**
 * @brief Records a field name, and reports it when it was given before in
 *        the same JSON object (cJSON keeps duplicate keys).
 * @param in  The input.
 * @param key The field name.
 * @return true when there is a problem (a duplicate, or too many fields),
 *         after reporting it; false when the name is new.
 * @par Callers
 *      input.c: add_entity_item(), input.c: add_json()
 */
static bool was_seen(input_t *in, const char *key)
{
    /* Note the direction: true means a PROBLEM (a duplicate, or too many
     * fields), as the name asks "was it seen already?". Duplicates must be
     * caught here: cJSON keeps both copies of a repeated key, and silently
     * using one of them would hide a mistake in the user's file. */
    for (int i = 0; i < in->seen_count; i++) {
        if (strcmp(key, in->seen[i]) == 0) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field provided more than once: %s", key);
            return true;
        }
    }

    if (in->seen_count >= LIBREFISH_INPUT_MAX_FIELDS) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE, "too many fields (max %i)",
                        LIBREFISH_INPUT_MAX_FIELDS);
        return true;
    }

    snprintf(in->seen[in->seen_count], sizeof(in->seen[0]), "%s", key);
    in->seen_count++;

    return false;
}

/**
 * @brief The shared table a fish field names by a single name, stored as an
 *        id in the fish row itself: "family" and "genus".
 * @param key The field name.
 * @return The table, or NULL for any other field.
 * @par Callers
 *      input.c: add_clear(), input.c: check_field_name(),
 *      input.c: resolve_json_value(), input.c: resolve_text_value()
 */
static const librefish_entity_t *lookup_table(const char *key)
{
    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        if (e->link_table == NULL && strcmp(e->fish_key, key) == 0) return e;
    }

    return NULL;
}

/**
 * @brief The shared table a fish links to by a list of names (baits, lures,
 *        rods), as its index in librefish_db_entity_at().
 * @param key The field name.
 * @return The index, or -1 for any other field.
 * @par Callers
 *      input.c: add_clear(), input.c: add_relation_json()
 */
static int linked_table_index(const char *key)
{
    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        if (e->link_table != NULL && strcmp(e->fish_key, key) == 0) return i;
    }

    return -1;
}

/* Checks a field name works out its column and type:
 *   - it must be a real field (or family/genus, stored as family_id and
 *       genus_id, which the user gives as names);
 *   - it must not be set automatically (date_added, date_updated);
 *   - it must not have been given already. */
/**
 * @brief Checks a fish field name and works out its column and type: it
 *        must be a fish column (or family/genus, given as names and stored
 *        as family_id/genus_id), and not an automatic field.
 * @param db          An open connection (for the live schema).
 * @param key         The field name.
 * @param column      Receives the column name.
 * @param column_size The size of @p column.
 * @param type        Receives the column type (TEXT for family/genus).
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_json()
 */
static bool check_field_name(sqlite3 *db, const char *key, char *column,
                             size_t column_size, field_type_t *type)
{
    const librefish_entity_t *lookup = lookup_table(key);

    if (lookup == NULL && !librefish_db_field_is_valid(db, key)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "invalid field name specified: %s", key);
        librefish_error_hint("use --help-more to list the available fields");
        return false;
    }

    if (is_automatic_field(key)) {
        librefish_error(
            LIBREFISH_ERROR_INVALID_VALUE,
            "field '%s' is automatically managed and cannot be changed", key);
        return false;
    }

    if (lookup != NULL) {
        snprintf(column, column_size, "%s", lookup->link_column);
        *type = FIELD_TYPE_TEXT; /* users always provide a name */
        return true;
    }

    snprintf(column, column_size, "%s", key);
    *type = librefish_db_field_type(db, key);
    if (*type == FIELD_TYPE_UNKNOWN) {
        librefish_error(LIBREFISH_ERROR_INTERNAL,
                        "cannot determine the data type of field input: %s",
                        key);
        return false;
    }

    return true;
}

/**
 * @brief Checks the name of a shared entry: valid text (see
 *        librefish_common_check_text()), at most LIBREFISH_NAME_MAX bytes,
 *        not only digits (that would be read as an id), and no space at the
 *        start or end.
 * @param key  The field it was given in, for the message.
 * @param name The name.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_entity_item(), input.c: add_name(),
 *      input.c: librefish_input_write_similar(), input.c: resolve_lookup()
 */
static bool check_name(const char *key, const char *name)
{
    if (!librefish_common_check_text(key, name)) return false;

    if (strlen(name) > LIBREFISH_NAME_MAX) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "name in '%s' is too long (%zu bytes, max %d)", key,
                        strlen(name), LIBREFISH_NAME_MAX);
        return false;
    }

    /* strspn counts the leading characters found in the set: when that is
     * the whole name, it is only digits */
    if (strspn(name, "0123456789") == strlen(name)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "a name in '%s' cannot be only digits: %s", key, name);
        librefish_error_hint("target(s) that are all digits are read as an id");
        return false;
    }

    if (isspace((unsigned char)name[0]) ||
        isspace((unsigned char)name[strlen(name) - 1])) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "name in '%s' starts or ends with a space: '%s'", key,
                        name);
        return false;
    }

    return true;
}

/* Family and genus are stored as ids into their own tables - turn the name
 * into its id, creating the family or genus when it is new. */

/**
 * @brief Turns a family or genus name into its id for the fish row,
 *        creating the family or genus (name only) when it is new.
 * @param db   An open connection.
 * @param e    The table (family or genus).
 * @param name The name given.
 * @param f    Receives the integer id.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: resolve_json_value(), input.c: resolve_text_value()
 */
static bool resolve_lookup(sqlite3 *db, const librefish_entity_t *e,
                           const char *name, resolved_field_t *f)
{
    /* This function performs the only write operation in this file,
     * used for creating new family and genus tables when they don't
     * already exist in DB during data input. This occurs in the same
     * transaction. */
    if (!check_name(e->fish_key, name)) return false;

    int id = librefish_db_entity_get_or_create(db, e, name);
    if (id < 1) {
        librefish_common_db_error(db, "failed to find or create %s '%s'",
                                  e->noun, name);
        return false;
    }

    f->type = FIELD_TYPE_INTEGER;
    f->int_value = id;
    return true;
}

/**
 * @brief Converts a value given as text to its column's type: a whole
 *        number (strtol, range-checked), a real number (strtod, finite), or
 *        checked text; family and genus names become their ids.
 * @param db    An open connection.
 * @param key   The field name.
 * @param type  The column type.
 * @param value The text.
 * @param f     Receives the converted value.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: resolve_json_value()
 */
static bool resolve_text_value(sqlite3 *db, const char *key, field_type_t type,
                               const char *value, resolved_field_t *f)
{
    const librefish_entity_t *lookup = lookup_table(key);
    if (lookup != NULL) return resolve_lookup(db, lookup, value, f);

    char *end = NULL;
    f->type = type;

    /* Listing every enum value (no default) has the compiler warn when a
     * new field type is added and not handled */
    switch (type) {
    case FIELD_TYPE_INTEGER:
        errno = 0;
        f->int_value = strtol(value, &end, 10);
        if (end == value || *end != '\0' || errno == ERANGE) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects a whole number, got %s", key,
                            value);
            return false;
        }

        return true;
    case FIELD_TYPE_REAL:
        errno = 0;
        f->real_value = strtod(value, &end);
        if (end == value || *end != '\0' || errno == ERANGE) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects a number, got: %s", key, value);
            return false;
        }

        if (isfinite(f->real_value) == 0) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "provided value for key %s is out of range: %g",
                            key, f->real_value);
            librefish_error_hint("field '%s' expects a finite number", key);
            return false;
        }

        return true;
    case FIELD_TYPE_TEXT:
        if (!librefish_common_check_text(key, value)) return false;
        /* A field with a word list only takes its words */
        if (!librefish_words_check(key, value)) return false;
        f->text_value = value;
        return true;
    case FIELD_TYPE_BLOB:
    case FIELD_TYPE_UNKNOWN:
        break;
    }

    librefish_error(LIBREFISH_ERROR_INTERNAL,
                    "field '%s' has a type that cannot be set from text", key);
    return false;
}

/**
 * @brief Clears one field on modify (the field given as null): a column
 *        becomes NULL, a list (baits, lures, rods, geo) becomes empty.
 * @param db   An open connection.
 * @param in   The input.
 * @param name The field name.
 * @return false after reporting an error (an automatic or unknown field).
 * @par Callers
 *      input.c: add_json()
 */
static bool add_clear(sqlite3 *db, input_t *in, const char *name)
{
    if (is_automatic_field(name)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "field '%s' is set automatically and cannot be cleared",
                        name);
        return false;
    }

    int linked = linked_table_index(name);
    if (linked >= 0) {
        in->links_given[linked] = true; /* given, and empty */
        return true;
    }

    if (strcmp(name, "geo") == 0) {
        in->clear_geo = true;
        return true;
    }

    const librefish_entity_t *lookup = lookup_table(name);
    if (lookup != NULL) return add_null_column(in, lookup->link_column);

    if (!librefish_db_field_is_valid(db, name)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "invalid field name to clear: %s", name);
        librefish_error_hint("use --help-more to list the available fields");
        return false;
    }

    return add_null_column(in, name);
}

/*
 * =============================================== JSON handling (internal)
 */

/**
 * @brief Converts one JSON value to its column's type: a number for a
 *        number column (a whole number for INTEGER, in range), a string for
 *        TEXT (checked by librefish_words_check() too); family and genus
 *        names become their ids.
 * @param db   An open connection.
 * @param key  The field name.
 * @param type The column type.
 * @param item The JSON value.
 * @param f    Receives the converted value.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_json()
 */
static bool resolve_json_value(sqlite3 *db, const char *key, field_type_t type,
                               const cJSON *item, resolved_field_t *f)
{
    const librefish_entity_t *lookup = lookup_table(key);
    if (lookup != NULL) {
        if (!cJSON_IsString(item)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects a text value", key);
            return false;
        }

        return resolve_lookup(db, lookup, item->valuestring, f);
    }

    if (strcmp(key, "active_months") == 0) {
        unsigned int mask = 0;
        if (!librefish_util_parse_months_json(item, &mask)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "invalid value for active_months");
            librefish_error_hint("provide an array of month numbers 1-12, each "
                                 "listed only once");
            return false;
        }

        f->type = FIELD_TYPE_INTEGER;
        f->int_value = (long)mask;
        return true;
    }

    if (cJSON_IsString(item)) {
        return resolve_text_value(db, key, type, item->valuestring, f);
    }

    if (cJSON_IsNumber(item) && type == FIELD_TYPE_INTEGER) {
        double value = item->valuedouble;
        /* Check the range before converting to prevent undefined behavior
         * between typecasting double that doesn't fit into a long */
        if (!(value >= (double)LONG_MIN && value < (double)LONG_MAX) ||
            value != (double)(long)value) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects a whole number, got: %g", key,
                            value);
            return false;
        }

        f->type = FIELD_TYPE_INTEGER;
        f->int_value = (long)value;
        return true;
    }

    if (cJSON_IsNumber(item) && type == FIELD_TYPE_REAL) {
        if (isfinite(item->valuedouble) == 0) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "provided value for key %s is out of range: %g",
                            key, item->valuedouble);
            librefish_error_hint("field '%s' expects a finite number", key);
            return false;
        }

        f->type = FIELD_TYPE_REAL;
        f->real_value = item->valuedouble;
        return true;
    }

    if (cJSON_IsNumber(item)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "field '%s' expects a text value, got a number", key);
        return false;
    }

    librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                    "unsupported JSON value for field: %s", key);
    librefish_error_hint("provide a string or a number");
    return false;
}

/**
 * @brief Make sure in->geo has room for one more geo area, growing the
 *        block of memory when it is full. Start with 16 areas, then twice
 *        as many each time, up to LIBREFISH_INPUT_MAX_GEO.
 * @param in The input struct.
 * @return true when there is room; false after reporting an error (out of
 *         memory). On false, the block and areas already in it are
 *         unchanged, and input_free() still frees them.
 * @par Callers
 *      input.c: add_geo_json()
 */
static bool reserve_geo(input_t *in)
{
    if (in->geo_count < in->geo_capacity) return true;

    /* Full (or no block yet, when both are 0) pick the new size. Doubling
     * keeps the number of realloc() calls small. Never grow past the
     * limit, add_geo_json() refuses more areas than that. */
    int new_capacity = (in->geo_capacity == 0) ? 16 : in->geo_capacity * 2;
    if (new_capacity > LIBREFISH_INPUT_MAX_GEO) {
        new_capacity = LIBREFISH_INPUT_MAX_GEO;
    }

    /* Grow into a temporary pointer. On failure, realloc() returns us NULL
     * and leaves the old block valid, which is still ours to free.
     * Using in->geo == NULL, realloc() acts similar to malloc(), the size
     * is determined in size_t (same type realloc() takes), so
     * multiplication can't overflow an integer. */
    geo_area_t *bigger =
        realloc(in->geo, (size_t)new_capacity * sizeof(*bigger));
    if (bigger == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY,
                        "ran out of memory during geo areas allocation");
        return false;
    }

    in->geo = bigger;
    in->geo_capacity = new_capacity;
    return true;
}

/**
 * @brief Adds one geo area object to the input.
 * @param in  The input.
 * @param obj {"latitude", "longitude", "radius_meters", ["label"],
 *            ["country"]}.
 * @return false after reporting an error (too many, or invalid).
 * @par Callers
 *      input.c: add_relation_json()
 */
static bool add_geo_json(input_t *in, cJSON *obj)
{
    if (in->geo_count >= LIBREFISH_INPUT_MAX_GEO) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "too many geo areas (max %d)", LIBREFISH_INPUT_MAX_GEO);
        return false;
    }

    const cJSON *label_str = cJSON_GetObjectItemCaseSensitive(obj, "label");
    if (cJSON_IsString(label_str)) {
        if (!librefish_common_check_text("label", label_str->valuestring)) {
            return false;
        }

        if (strlen(label_str->valuestring) > sizeof(in->geo[0].label) - 1) {
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "too many characters passed for key 'label'");
            return false;
        }
    }

    const cJSON *country_str = cJSON_GetObjectItemCaseSensitive(obj, "country");
    if (cJSON_IsString(country_str)) {
        if (!librefish_common_check_text("country", country_str->valuestring)) {
            return false;
        }

        if (strlen(country_str->valuestring) > sizeof(in->geo[0].country) - 1) {
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "too many characters passed for key 'country'");
            return false;
        }
    }

    /* Reallocate memory to grow dynamically when a lot of geo areas are
     * provided at once, handle memory checking and errors. Writes
     * directly into in->geo[in->geo_count] which must exist, and must
     * come after the label and country checks so that a bad entry
     * doesn't grow the memory block. */
    if (!reserve_geo(in)) return false;

    if (!librefish_util_parse_geo_area_json(obj, &in->geo[in->geo_count])) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "invalid geo area in field 'geo'");
        librefish_error_hint("each geo area needs numeric latitude, longitude "
                             "and radius_meters");
        return false;
    }

    in->geo_count++;
    return true;
}

/**
 * @brief Adds one name to the link list of a linked table (baits, lures,
 *        rods), after checking it.
 * @param in    The input.
 * @param table The table's index (linked_table_index()).
 * @param key   The field name, for messages.
 * @param name  The entry's name.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_relation_json()
 */
static bool add_name(input_t *in, int table, const char *key, const char *name)
{
    if (!check_name(key, name)) return false;

    if (in->link_count[table] >= LIBREFISH_INPUT_MAX_NAMES) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "too many values for %s (max %d)", key,
                        LIBREFISH_INPUT_MAX_NAMES);
        return false;
    }

    snprintf(in->links[table][in->link_count[table]], sizeof(in->links[0][0]),
             "%s", name);
    in->link_count[table]++;
    return true;
}

/**
 * @brief Adds a list field of a fish: baits, lures and rods (a name or a
 *        list of names) or geo (an object or a list of objects). A given
 *        list replaces the old one.
 * @param in   The input.
 * @param key  "baits", "lures", "rods" or "geo".
 * @param item The JSON value.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_json()
 */
static bool add_relation_json(input_t *in, const char *key, cJSON *item)
{
    if (strcmp(key, "geo") == 0) {
        if (cJSON_IsObject(item)) return add_geo_json(in, item);

        if (!cJSON_IsArray(item)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field 'geo' expects an object or an array of "
                            "objects");
            return false;
        }

        cJSON *element = NULL;
        cJSON_ArrayForEach(element, item)
        {
            if (!cJSON_IsObject(element)) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "field 'geo' expects an array of objects");
                return false;
            }

            if (!add_geo_json(in, element)) return false;
        }

        return true;
    }

    int table = linked_table_index(key);
    if (table < 0) {
        librefish_error(LIBREFISH_ERROR_INTERNAL,
                        "no linked table for field '%s'", key);
        return false;
    }

    in->links_given[table] = true;

    if (cJSON_IsString(item)) {
        return add_name(in, table, key, item->valuestring);
    }

    if (!cJSON_IsArray(item)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "field '%s' expects a string or an array of strings",
                        key);
        return false;
    }

    cJSON *element = NULL;
    cJSON_ArrayForEach(element, item)
    {
        if (!cJSON_IsString(element)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects an array of strings", key);
            return false;
        }

        if (!add_name(in, table, key, element->valuestring)) return false;
    }

    return true;
}

/**
 * @brief Adds one member of a fish's JSON to the input: an image, a list,
 *        similar_species, a null (clear, on modify), or a column value.
 * @param db        An open connection.
 * @param in        The input.
 * @param item      The member (its name is item->string).
 * @param is_update true for modify (null clears); false for add (null
 *                  means not set).
 * @return false after reporting an error.
 * @par Callers
 *      input.c: collect_json()
 */
static bool add_json(sqlite3 *db, input_t *in, cJSON *item, bool is_update)
{
    const char *key = item->string;
    if (key == NULL) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "expected a JSON object of field names and values");
        return false;
    }

    if (was_seen(in, key)) return false;

    /* Images handle their own null: it clears the image on modify */
    if (librefish_images_is_key(key)) {
        return librefish_images_add_json(&in->images, key, item, is_update);
    }

    /* Look-alike fish, by scientific name; written with the relations */
    if (strcmp(key, "similar_species") == 0) {
        if (cJSON_IsNull(item)) {
            in->similar_given = is_update;
            return true;
        }

        const cJSON *entry = NULL;
        bool strings = cJSON_IsString(item);
        if (cJSON_IsArray(item)) {
            strings = true;
            cJSON_ArrayForEach(entry, item)
            {
                if (!cJSON_IsString(entry)) strings = false;
            }
        }

        if (!strings) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field 'similar_species' expects a scientific name "
                            "or a list of them");
            return false;
        }

        in->similar = item;
        in->similar_given = true;
        return true;
    }

    if (cJSON_IsNull(item)) {
        if (!is_update) return true; /* on import, null means not given */
        return add_clear(db, in, key);
    }

    if (librefish_db_field_is_relationship(key)) {
        /* During an update ('modify'), a missing key is untouched, null
         * clears, and providing a list replaces the existing one.
         * Specifically, the add_clear call marks the old links for
         * removal, so the new list replaces them instead of being added
         * to them */
        if (is_update && !add_clear(db, in, key)) return false;
        return add_relation_json(in, key, item);
    }

    char column[128];
    field_type_t type;

    if (!check_field_name(db, key, column, sizeof(column), &type)) return false;

    resolved_field_t *f = next_field(in, column);

    if (f == NULL) return false;

    if (!resolve_json_value(db, key, type, item, f)) return false;

    printty_debug("collected field %s (type %d)\n", f->column, (int)f->type);
    return true;
}

/*
 * ================================================== Writing relationships
 */

/* Replace, not merge, but only for lists that were given
 * (left out vs. given empty) */

/**
 * @brief Writes a fish's lists after its row: for each list the input
 *        gives, removes the old links (or geo areas) and adds the new ones
 *        (a new name creates its entry with only its name); then
 *        similar_species and images.
 * @param db      An open connection, inside the caller's transaction.
 * @param in      The collected input.
 * @param fish_id The fish.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_fish_json()
 */
static bool write_relations(sqlite3 *db, const input_t *in, int fish_id)
{
    /* Every list is REPLACED, never merged: for each list the JSON gave,
     * the fish's old rows go first (link_clear, clear_fish_geo_areas,
     * similar_clear inside write_similar), then the new ones are added.
     * A list the JSON did not mention is left exactly as it is; that is
     * the difference between "left out" (keep) and "given empty, or null"
     * (remove all). This runs after the fish row exists (add) or before
     * its update (modify): links need the fish's id, nothing else. */
    for (int t = 0; t < librefish_db_entity_count(); t++) {
        if (!in->links_given[t]) continue;

        const librefish_entity_t *e = librefish_db_entity_at(t);
        if (!librefish_db_link_clear(db, e, fish_id)) {
            librefish_common_db_error(db, "failed to remove the existing %s",
                                      e->plural);
            return false;
        }

        for (int i = 0; i < in->link_count[t]; i++) {
            int entry_id =
                librefish_db_entity_get_or_create(db, e, in->links[t][i]);
            if (entry_id < 0 ||
                !librefish_db_link_add(db, e, fish_id, entry_id)) {
                librefish_common_db_error(db, "failed to add %s '%s'", e->noun,
                                          in->links[t][i]);
                return false;
            }
        }
    }

    if (in->clear_geo && !librefish_db_clear_fish_geo_areas(db, fish_id)) {
        librefish_common_db_error(db, "failed to remove existing geo areas");
        return false;
    }

    for (int i = 0; i < in->geo_count; i++) {
        if (!librefish_db_add_geo_area(db, fish_id, &in->geo[i])) {
            bool invalid =
                librefish_common_db_status(db) == LIBREFISH_ERROR_INVALID_VALUE;
            librefish_common_db_error(db, "failed to add geo area");
            if (invalid) {
                librefish_error_hint("latitude is -90 to 90, longitude -180 to "
                                     "180, radius_meters 1 to 99999");
            }

            return false;
        }
    }

    if (in->similar_given &&
        !librefish_input_write_similar(db, fish_id, in->similar, false))
        return false;

    char label[32];
    snprintf(label, sizeof(label), "fish %i", fish_id);
    return librefish_images_write(db, &in->images, "fish_id", fish_id, label);
}

bool librefish_input_write_similar(sqlite3 *db, int fish_id, const cJSON *names,
                                   bool skip_missing)
{
    if (!librefish_db_similar_clear(db, fish_id)) {
        librefish_common_db_error(
            db, "failed to remove the similar species of fish %i", fish_id);
        return false;
    }

    /* One name, or a list of names; NULL only clears */
    const cJSON *name = cJSON_IsArray(names) ? names->child : names;
    while (name != NULL) {
        if (!cJSON_IsString(name)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field 'similar_species' expects a scientific name "
                            "or a list of them");
            return false;
        }

        if (!check_name("similar_species", name->valuestring)) return false;

        int similar_id = librefish_db_resolve_fish_id(db, name->valuestring);
        if (similar_id < 0 && librefish_common_db_status(db) != LIBREFISH_OK) {
            librefish_common_db_error(db, "failed to look up '%s'",
                                      name->valuestring);
            return false;
        }

        if (similar_id == fish_id) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "a fish cannot be its own similar species: %s",
                            name->valuestring);
            return false;
        }

        if (similar_id < 0 && skip_missing) {
            /* An import may bring a fish without the fish it resembles */
            if (!output_json_mode()) {
                style_warning("similar species '%s' is not in the database; "
                              "the link was skipped\n",
                              name->valuestring);
            }
        } else if (similar_id < 0) {
            librefish_error(LIBREFISH_ERROR_NOT_FOUND,
                            "no fish '%s' for similar_species",
                            name->valuestring);
            librefish_error_hint("similar species are fish of this database, "
                                 "by scientific name; add that fish first");
            return false;
        } else if (!librefish_db_similar_add(db, fish_id, similar_id)) {
            librefish_common_db_error(
                db, "failed to link '%s' as a similar species",
                name->valuestring);
            return false;
        }

        name = cJSON_IsArray(names) ? name->next : NULL;
    }

    return true;
}

/*
 * ======================================== Applying a JSON fish (internal)
 */

/**
 * @brief Collects a whole fish JSON object into the input, then loads the
 *        image files it names.
 * @param db        An open connection.
 * @param in        The input (initialized).
 * @param root      The fish's JSON object.
 * @param is_update true for modify.
 * @return false after reporting the first error.
 * @par Callers
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_fish_json()
 */
static bool collect_json(sqlite3 *db, input_t *in, cJSON *root, bool is_update)
{
    /* Step 1 of every write: check and convert EVERY member before
     * anything is written, so the first bad value is reported against the
     * file and nothing is half-written. Images load last, after every
     * other field passed: a typo in field 20 is reported without first
     * reading a 10 MB photo for nothing. (The only write during this step
     * is resolve_lookup() creating a new family or genus, inside the same
     * transaction, so a later error undoes it too.) */
    cJSON *item = NULL;
    cJSON_ArrayForEach(item, root)
    {
        if (!add_json(db, in, item, is_update)) return false;
    }

    return librefish_images_load(&in->images);
}

/*
 * =============================================== Operations and processes
 */

bool librefish_input_add_fish_json(sqlite3 *db, cJSON *root, int *fish_id_out)
{
    /* Cleanup block initializations */
    bool ok = false;
    bool in_transaction = false;
    int fish_id = -1;

    /* Static: the input is too large to keep on the stack. One fish is
     * added at a time, so one copy is enough */
    static input_t input;
    input_init(&input);

    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start a transaction");
        goto cleanup;
    }

    in_transaction = true;

    if (!collect_json(db, &input, root, false)) goto cleanup;

    if (!librefish_db_add_fish(db, input.fields, input.field_count)) {
        bool invalid =
            librefish_common_db_status(db) == LIBREFISH_ERROR_INVALID_VALUE;
        librefish_common_db_error(db, "failed to add fish");
        if (invalid) {
            librefish_error_hint(
                "a fish needs common_name and scientific_name; a number may be "
                "out of range, or a min over its max");
        }

        goto cleanup;
    }

    fish_id = (int)sqlite3_last_insert_rowid(db);

    if (!write_relations(db, &input, fish_id)) goto cleanup;

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save new fish entry");
        goto cleanup;
    }

    in_transaction = false;
    *fish_id_out = fish_id;
    ok = true;

cleanup:
    if (in_transaction) librefish_db_rollback(db);
    input_free(&input);
    return ok;
}

bool librefish_input_update_fish_json(sqlite3 *db, cJSON *root, int fish_id)
{
    /* Cleanup block initializations */
    bool ok = false;
    bool in_transaction = false;

    static input_t input;
    input_init(&input);

    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start a transaction");
        goto cleanup;
    }

    in_transaction = true;

    if (!collect_json(db, &input, root, true)) goto cleanup;
    if (!write_relations(db, &input, fish_id)) goto cleanup;

    /* Always runs, even with no field to set, so date_updated also
     * records a change of links, geo areas or images */
    if (!librefish_db_update_fish(db, input.fields, input.field_count,
                                  input.null_columns, input.null_count,
                                  fish_id)) {
        bool invalid =
            librefish_common_db_status(db) == LIBREFISH_ERROR_INVALID_VALUE;
        librefish_common_db_error(db, "failed to update fish %i", fish_id);
        if (invalid) {
            librefish_error_hint(
                "a number is out of range, or a min is over its max");
        }

        goto cleanup;
    }

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save the changes to fish %i",
                                  fish_id);
        goto cleanup;
    }

    in_transaction = false;
    ok = true;

cleanup:
    if (in_transaction) librefish_db_rollback(db);
    input_free(&input);
    return ok;
}

/*
 * =================== Shared entries: lures, baits, rods, families, genera
 */

/**
 * @brief Prints a hint listing the fields a shared table takes ("a lure
 *        takes: name, lure_type, ...").
 * @param e The table.
 * @par Callers
 *      input.c: add_entity_item()
 */
static void hint_entity_fields(const librefish_entity_t *e)
{
    char list[400] = "name";
    size_t used = strlen(list);

    for (int i = 0; i < e->field_count; i++) {
        int n = snprintf(list + used, sizeof(list) - used, ", %s",
                         e->fields[i].name);
        if (n < 0 || (size_t)n >= sizeof(list) - used) break;
        used += (size_t)n;
    }

    librefish_error_hint(
        "a %s takes: %s%s", e->noun, list,
        e->image_column != NULL ? ", thumbnail, primary_photo, photos" : "");
}

/**
 * @brief Adds one member of a shared entry's JSON to the input: an image
 *        (tables with images only), the name, or one of the table's fields.
 * @param e         The table.
 * @param in        The input.
 * @param item      The member.
 * @param is_update true for modify (null clears).
 * @return false after reporting an error.
 * @par Callers
 *      input.c: collect_entity()
 */
static bool add_entity_item(const librefish_entity_t *e, input_t *in,
                            const cJSON *item, bool is_update)
{
    const char *key = item->string;
    if (key == NULL) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "expected a JSON object of field names and values");
        return false;
    }

    if (was_seen(in, key)) return false;

    if (librefish_images_is_key(key) && e->image_column != NULL) {
        return librefish_images_add_json(&in->images, key, item, is_update);
    }

    if (strcmp(key, "name") == 0) {
        if (!cJSON_IsString(item)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "the name of a %s expects text", e->noun);
            return false;
        }

        if (!check_name("name", item->valuestring)) return false;

        resolved_field_t *f = next_field(in, "name");
        if (f == NULL) return false;
        f->type = FIELD_TYPE_TEXT;
        f->text_value = item->valuestring;
        return true;
    }

    field_type_t type = librefish_db_entity_field_type(e, key);
    if (type == FIELD_TYPE_UNKNOWN) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "unknown field '%s' for a %s", key, e->noun);
        hint_entity_fields(e);
        return false;
    }

    if (cJSON_IsNull(item)) {
        if (!is_update) return true;
        return add_null_column(in, key);
    }

    resolved_field_t *f = next_field(in, key);
    if (f == NULL) return false;

    if (type == FIELD_TYPE_TEXT) {
        if (!cJSON_IsString(item)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects text", key);
            if (strncmp(key, "hook_size", 9) == 0) {
                librefish_error_hint(
                    "hook sizes are text, such as \"6\" or \"2/0\"");
            }

            return false;
        }

        if (!librefish_common_check_text(key, item->valuestring)) return false;
        if (!librefish_words_check(key, item->valuestring)) return false;
        f->type = FIELD_TYPE_TEXT;
        f->text_value = item->valuestring;
        return true;
    }

    if (!cJSON_IsNumber(item)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "field '%s' expects a number", key);
        return false;
    }

    double value = item->valuedouble;
    if (type == FIELD_TYPE_INTEGER) {
        /* Check the range before converting, a double that does not fit
         * in a long is undefined behavior */
        if (!(value >= (double)LONG_MIN && value < (double)LONG_MAX) ||
            value != (double)(long)value) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "field '%s' expects a whole number, got: %g", key,
                            value);
            return false;
        }

        f->type = FIELD_TYPE_INTEGER;
        f->int_value = (long)value;
        return true;
    }

    if (isfinite(value) == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "provided value for key %s is out of range: %g", key,
                        value);
        librefish_error_hint("field '%s' expects a finite number", key);
        return false;
    }

    f->type = FIELD_TYPE_REAL;
    f->real_value = value;
    return true;
}

/**
 * @brief Reports a failed write of a shared entry, with a hint for the two
 *        common reasons (the name exists already; a number out of range or
 *        a min over its max).
 * @param db     The connection (holds the reason).
 * @param e      The table.
 * @param action "add" or "update", for the message.
 * @param label  The entry's name or id, for the message.
 * @par Callers
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_update_entity_json()
 */
static void entity_write_error(sqlite3 *db, const librefish_entity_t *e,
                               const char *action, const char *label)
{
    librefish_error_status_t st = librefish_common_db_status(db);
    librefish_common_db_error(db, "failed to %s %s", action, label);

    if (st == LIBREFISH_ERROR_DUPLICATE) {
        librefish_error_hint("a %s with that name already exists", e->noun);
    } else if (st == LIBREFISH_ERROR_INVALID_VALUE) {
        librefish_error_hint(
            "a number is out of range, or a min is over its max");
    }
}

/**
 * @brief Collects a shared entry's JSON object into the input, then loads
 *        the image files it names.
 * @param e         The table.
 * @param in        The input (initialized).
 * @param root      The entry's JSON object.
 * @param is_update true for modify.
 * @return false after reporting the first error.
 * @par Callers
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_update_entity_json()
 */
static bool collect_entity(const librefish_entity_t *e, input_t *in,
                           const cJSON *root, bool is_update)
{
    const cJSON *item = NULL;
    cJSON_ArrayForEach(item, root)
    {
        if (!add_entity_item(e, in, item, is_update)) return false;
    }

    return librefish_images_load(&in->images);
}

bool librefish_input_add_entity_json(sqlite3 *db, const librefish_entity_t *e,
                                     const cJSON *root, int *id_out)
{
    bool ok = false;
    bool in_transaction = false;
    static input_t input;
    input_init(&input);

    const cJSON *name = cJSON_GetObjectItemCaseSensitive(root, "name");
    if (!cJSON_IsString(name)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE, "a %s needs a name",
                        e->noun);
        goto cleanup;
    }

    char label[LIBREFISH_NAME_MAX + 32];
    snprintf(label, sizeof(label), "%s '%s'", e->noun, name->valuestring);

    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start a transaction");
        goto cleanup;
    }

    in_transaction = true;

    if (!collect_entity(e, &input, root, false)) goto cleanup;

    if (!librefish_db_insert_row(db, e->table, input.fields, input.field_count,
                                 false)) {
        entity_write_error(db, e, "add", label);
        goto cleanup;
    }

    int id = (int)sqlite3_last_insert_rowid(db);

    if (e->image_column != NULL &&
        !librefish_images_write(db, &input.images, e->image_column, id,
                                label)) {
        goto cleanup;
    }

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save %s", label);
        goto cleanup;
    }

    in_transaction = false;
    *id_out = id;
    ok = true;

cleanup:
    if (in_transaction) librefish_db_rollback(db);
    input_free(&input);
    return ok;
}

bool librefish_input_update_entity_json(sqlite3 *db,
                                        const librefish_entity_t *e,
                                        const cJSON *root, int id)
{
    bool ok = false;
    bool in_transaction = false;
    static input_t input;
    input_init(&input);

    char label[64];
    snprintf(label, sizeof(label), "%s %i", e->noun, id);

    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start a transaction");
        goto cleanup;
    }

    in_transaction = true;

    if (!collect_entity(e, &input, root, true)) goto cleanup;

    if ((input.field_count > 0 || input.null_count > 0) &&
        !librefish_db_update_row(db, e->table, input.fields, input.field_count,
                                 input.null_columns, input.null_count, id,
                                 false)) {
        entity_write_error(db, e, "update", label);
        goto cleanup;
    }

    if (e->image_column != NULL &&
        !librefish_images_write(db, &input.images, e->image_column, id,
                                label)) {
        goto cleanup;
    }

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save the changes to %s",
                                  label);
        goto cleanup;
    }

    in_transaction = false;
    ok = true;

cleanup:
    if (in_transaction) librefish_db_rollback(db);
    input_free(&input);
    return ok;
}
