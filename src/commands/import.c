/**
 * @file import.c
 * @brief Writing whole entries - fish, and entries of the shared tables -
 *        by their unique name: the import command, and add.
 *
 * The rule, for every entry (a fish's scientific_name, an entry's name):
 *   - the name is new                  -> the entry is created
 *   - it exists, with the same data    -> skipped: nothing would change
 *   - it exists, with different data   -> a conflict: overwritten only when
 *     the user says so (the prompt, or --force), and then the entry
 *     becomes exactly what the file holds. Nothing is merged: a field the
 *     file leaves out is cleared. The one exception is images: a file
 *     without any image (an 'export --no-images') keeps the stored ones.
 * Ids never decide: they only mean something inside one database.
 *
 * Everything one command writes happens in one transaction - every file,
 * every entry of a bundle - so it goes in completely, or not at all. A
 * bundle is read in table order (families, genera, baits, lures, rods,
 * then fish) so every name a fish links to exists before the fish.
 */

#include <ctype.h>
#include <errno.h>
#include "commands.h"

/*
 * Structure:
 *      run_import() ->
 *          read_import_file() -> (per file)
 *          collect_items() -> items[] (table order) ->
 *              add_bundle_items() ->
 *      librefish_import_items(items) (add.c) ->
 *          detach "similar_species" from every fish (held back) ->
 *          run_items() BEGIN ->
 *              classify() each item:
 *                  new -> written now |
 *                  same -> UNCHANGED |
 *                  different -> CONFLICT
 *              (--check rolls back here)
 *              confirm_overwrites() each confliect is overwritten ->
 *              write the held-back similar_species of every written fish
 *                  COMMIT (or ROLLBACK)
 *          reattach "similar_species"
 *      report() / report_check()
 */

/* -------- Making a file's entry comparable with the stored one -------- */

/**
 * @brief Tells whether an entry's JSON names any image (thumbnail,
 *        primary_photo or photos).
 * @param object The entry.
 * @return true when one of the three keys is present (even as null).
 * @par Callers
 *      import.c: classify(), import.c: overwrite()
 */
static bool has_images(const cJSON *object)
{
    return cJSON_GetObjectItemCaseSensitive(object, "thumbnail") != NULL ||
           cJSON_GetObjectItemCaseSensitive(object, "primary_photo") != NULL ||
           cJSON_GetObjectItemCaseSensitive(object, "photos") != NULL;
}

/**
 * @brief Removes the three image keys from an entry's JSON.
 * @param object The entry, changed in place.
 * @par Callers
 *      import.c: classify(), import.c: comparable(), import.c: overwrite()
 */
static void delete_images(cJSON *object)
{
    cJSON_DeleteItemFromObjectCaseSensitive(object, "thumbnail");
    cJSON_DeleteItemFromObjectCaseSensitive(object, "primary_photo");
    cJSON_DeleteItemFromObjectCaseSensitive(object, "photos");
}

/**
 * @brief Removes the "id" of every photo in an entry's JSON: a file's photo
 *        ids belong to the database it was exported from.
 * @param object The entry, changed in place.
 * @par Callers
 *      import.c: classify(), import.c: overwrite()
 */
static void drop_photo_ids(cJSON *object)
{
    cJSON *photo = NULL;
    cJSON_ArrayForEach(photo,
                       cJSON_GetObjectItemCaseSensitive(object, "photos"))
    {
        cJSON_DeleteItemFromObjectCaseSensitive(photo, "id");
    }
}

/**
 * @brief Turns one image of a file (a path, {"file"} or {"base64"}) into
 *        the way a stored image reads back: {"filename", "mime", "base64"},
 *        plus the caption of a photo.
 *
 * The base64 is decoded and encoded again, so a line-wrapped file compares
 * equal to the stored image.
 *
 * @param image The image as the file gives it.
 * @return A new object, or NULL when it cannot be read (the entry then
 *         counts as different, and the write reports the real error).
 * @par Callers
 *      import.c: comparable()
 */
static cJSON *stored_form(const cJSON *image)
{
    const char *path = cJSON_IsString(image) ? image->valuestring : NULL;
    const cJSON *file = cJSON_GetObjectItemCaseSensitive(image, "file");
    const cJSON *filename = cJSON_GetObjectItemCaseSensitive(image, "filename");
    const cJSON *mime = cJSON_GetObjectItemCaseSensitive(image, "mime");
    const cJSON *data = cJSON_GetObjectItemCaseSensitive(image, "base64");
    const cJSON *caption = cJSON_GetObjectItemCaseSensitive(image, "caption");
    if (cJSON_IsString(file)) path = file->valuestring;

    unsigned char *bytes = NULL;
    size_t size = 0;

    if (path != NULL) {
        bytes =
            librefish_util_read_binary_file(path, LIBREFISH_IMAGE_MAX, &size);
    } else if (cJSON_IsString(data)) {
        /* Line breaks and spaces are not data */
        size_t length = strlen(data->valuestring);
        char *compact = malloc(length + 1);
        if (compact == NULL) return NULL;

        size_t used = 0;
        for (size_t i = 0; i < length; i++) {
            if (!isspace((unsigned char)data->valuestring[i])) {
                compact[used] = data->valuestring[i];
                used++;
            }
        }

        compact[used] = '\0';
        bytes = b64lite_decode(compact, used, &size);
        free(compact);
    }

    if (bytes == NULL) return NULL;

    size_t encoded_size = 0;
    char *encoded = b64lite_encode(bytes, size, &encoded_size);
    const char *detected = path != NULL
                               ? librefish_util_mime_from_extension(path)
                               : librefish_util_mime_from_data(bytes, size);
    free(bytes);
    if (encoded == NULL) return NULL;

    const char *name = cJSON_IsString(filename) ? filename->valuestring : path;
    cJSON *out = cJSON_CreateObject();
    if (name != NULL) {
        cJSON_AddStringToObject(out, "filename", librefish_util_basename(name));
    }

    if (cJSON_IsString(mime)) {
        cJSON_AddStringToObject(out, "mime", mime->valuestring);
    } else if (detected != NULL) {
        cJSON_AddStringToObject(out, "mime", detected);
    }

    if (cJSON_IsString(caption)) {
        cJSON_AddStringToObject(out, "caption", caption->valuestring);
    }

    cJSON_AddStringToObject(out, "base64", encoded);
    free(encoded);
    return out;
}

/**
 * @brief A copy of a file's entry written the way the stored entry reads
 *        back (no nulls, no empty lists, images in their stored form, no
 *        photo ids), so the two can be compared with cJSON_Compare().
 * @param entry       The entry from the file.
 * @param with_images false to leave the images out of the comparison.
 * @return A new object, or NULL when out of memory.
 * @par Callers
 *      import.c: classify()
 */
static cJSON *comparable(const cJSON *entry, bool with_images)
{
    cJSON *copy = cJSON_Duplicate(entry, true);
    if (copy == NULL) return NULL;

    cJSON *item = copy->child;
    while (item != NULL) {
        cJSON *next = item->next;
        bool empty_list = cJSON_IsArray(item) &&
                          cJSON_GetArraySize(item) == 0 &&
                          strcmp(item->string, "active_months") != 0;

        if (cJSON_IsNull(item) || empty_list) {
            cJSON_Delete(cJSON_DetachItemViaPointer(copy, item));
        }

        item = next;
    }

    if (!with_images) {
        delete_images(copy);
        return copy;
    }

    static const char *const SINGLES[] = {"thumbnail", "primary_photo"};
    for (int i = 0; i < 2; i++) {
        cJSON *image = cJSON_GetObjectItemCaseSensitive(copy, SINGLES[i]);
        if (image == NULL) continue;

        cJSON *form = stored_form(image);
        if (form != NULL) {
            cJSON_ReplaceItemInObjectCaseSensitive(copy, SINGLES[i], form);
        }
    }

    cJSON *photos = cJSON_GetObjectItemCaseSensitive(copy, "photos");
    for (int i = 0; i < cJSON_GetArraySize(photos); i++) {
        cJSON *form = stored_form(cJSON_GetArrayItem(photos, i));
        if (form != NULL) cJSON_ReplaceItemInArray(photos, i, form);
    }

    return copy;
}

/**
 * @brief Lists the keys whose values differ between the stored entry and
 *        the file's: "weight_max, description".
 * @param stored   The stored entry (comparable form).
 * @param incoming The file's entry (comparable form).
 * @param out      Receives the list (cut to fit).
 * @param out_size The size of @p out.
 * @par Callers
 *      import.c: classify()
 */
static void differing_keys(const cJSON *stored, const cJSON *incoming,
                           char *out, size_t out_size)
{
    out[0] = '\0';
    size_t used = 0;
    const cJSON *sides[2] = {stored, incoming};

    for (int side = 0; side < 2; side++) {
        const cJSON *item = NULL;
        cJSON_ArrayForEach(item, sides[side])
        {
            const cJSON *other =
                cJSON_GetObjectItemCaseSensitive(sides[1 - side], item->string);
            /* The second pass only adds the keys the first never saw */
            bool differs =
                side == 0 ? (other == NULL || !cJSON_Compare(item, other, true))
                          : other == NULL;
            if (!differs) continue;

            /* Room is kept for ", ..." to show the list goes on */
            int n = snprintf(out + used, out_size - used, "%s%s",
                             used > 0 ? ", " : "", item->string);
            if (n < 0 || (size_t)n >= out_size - used - 6) {
                snprintf(out + used, out_size - used, ", ...");
                return;
            }

            used += (size_t)n;
        }
    }
}

/* ---- One run ---- */

/**
 * @brief How many entries of each table had each outcome. Index i is the
 *        shared table librefish_db_entity_at(i); the last slot is fish.
 */
typedef struct {
    int added[LIBREFISH_TABLES_MAX + 1]; /**< new entries, per table slot */
    int unchanged[LIBREFISH_TABLES_MAX +
                  1]; /**< skipped (same data), per slot */
    int overwritten[LIBREFISH_TABLES_MAX + 1]; /**< replaced, per slot */
} counts_t;

/**
 * @brief The index of an entry's table in counts_t.
 * @param e The table, or NULL for fish.
 * @return Its index; librefish_db_entity_count() for fish.
 * @par Callers
 *      images.c: read_image_object(), import.c: report(),
 *      import.c: report_check()
 */
static int slot(const librefish_entity_t *e)
{
    for (int i = 0; e != NULL && i < librefish_db_entity_count(); i++) {
        if (librefish_db_entity_at(i) == e) return i;
    }

    return librefish_db_entity_count();
}

/**
 * @brief The noun of an item's table, for messages.
 * @param item The item.
 * @return "lure", "rod" ... or "fish".
 * @par Callers
 *      import.c: classify(), import.c: confirm_overwrites(),
 *      import.c: look_up(), import.c: overwrite(), import.c: report_check()
 */
static const char *kind_of(const librefish_import_item_t *item)
{
    return item->e != NULL ? item->e->noun : "fish";
}

/**
 * @brief The name an item is matched by: "name", or "scientific_name" for
 *        a fish.
 * @param item The item.
 * @return The name, or "" when it has none.
 * @par Callers
 *      import.c: classify(), import.c: confirm_overwrites(),
 *      import.c: look_up(), import.c: overwrite(), import.c: report(),
 *      import.c: report_check()
 */
static const char *name_of(const librefish_import_item_t *item)
{
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(
        item->json, item->e != NULL ? "name" : "scientific_name");
    return cJSON_IsString(name) ? name->valuestring : "";
}

/**
 * @brief Finds the existing id of an item by its name.
 * @param db   An open connection.
 * @param item The item; its JSON must be an object with a name.
 * @param id   Receives the id, or -1 when the name is new.
 * @return false after reporting an error (not an object, no name, or a
 *         failed lookup).
 * @par Callers
 *      import.c: classify()
 */
static bool look_up(sqlite3 *db, const librefish_import_item_t *item, int *id)
{
    const char *key = item->e != NULL ? "name" : "scientific_name";

    if (!cJSON_IsObject(item->json)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "an entry of %s is not an object",
                        item->e != NULL ? item->e->plural : "fish");
        return false;
    }

    if (!cJSON_IsString(cJSON_GetObjectItemCaseSensitive(item->json, key))) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE, "a %s needs a %s",
                        kind_of(item), key);

        /* A lure or rod file ('lure export') given to the fish import */
        if (item->e == NULL && !item->in_bundle &&
            cJSON_GetObjectItemCaseSensitive(item->json, "name") != NULL) {
            librefish_error_hint("this looks like a rod, lure, bait, family or "
                                 "genus - import it with '" PROGRAM_NAME
                                 " <table> import FILE'");
        }

        return false;
    }

    /* By name only: a name is never all digits, and an id never decides */
    const char *name = name_of(item);
    *id = item->e != NULL ? librefish_db_entity_find_id(db, item->e, name)
                          : librefish_db_resolve_fish_id(db, name);
    if (*id < 0 && librefish_common_db_status(db) != LIBREFISH_OK) {
        librefish_common_db_error(db, "failed to look up %s '%s'",
                                  kind_of(item), name);
        return false;
    }

    return true;
}

/**
 * @brief Decides whether an item is new, the same as the stored entry, or
 *        different; a new item is written right away.
 * @param db   An open connection, inside the import's transaction.
 * @param item The item; its outcome, id and differing keys are set.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: run_items()
 */
static bool classify(sqlite3 *db, librefish_import_item_t *item)
{
    /* This function hadles the decision between NEW | SAME | DIFFERENT,
     * for one item only. Call look_up() to find the item's id, and if
     * the return for the data pulled / converted out from the database
     * is:
     * New - written immediately, librefish_input_add_*_json() like add.c
     * Existing - both ends to JSON, and use cJSON_Compare():
     *              stored side comes from get_fish() / entity_get()
     *              file side comes from comparable()
     */
    int id = -1;
    if (!look_up(db, item, &id)) return false;

    /* A new name is written right away, not after the loop: a later item
     * of the same import may link to it (a bundle's fish naming the
     * bundle's lure), and that item's own classify() must find it in the
     * database. The transaction still undoes it if anything fails. */
    if (id < 0) {
        bool ok =
            item->e != NULL
                ? librefish_input_add_entity_json(db, item->e, item->json, &id)
                : librefish_input_add_fish_json(db, item->json, &id);
        if (!ok) return false;

        item->id = id;
        item->outcome = LIBREFISH_IMPORT_ADDED;
        return true;
    }

    bool with_images = has_images(item->json);
    cJSON *stored =
        item->e != NULL
            ? librefish_db_entity_get(db, item->e, id, true, with_images)
            : librefish_db_get_fish(db, id, true, with_images);
    cJSON *incoming = comparable(item->json, with_images);
    if (stored == NULL || incoming == NULL) {
        cJSON_Delete(stored);
        cJSON_Delete(incoming);
        librefish_common_db_error(db, "failed to read %s '%s'", kind_of(item),
                                  name_of(item));
        return false;
    }

    drop_photo_ids(stored);
    if (!with_images) delete_images(stored);

    /* The held-back look-alikes count too, as far as those fish exist:
     * a link to a fish that is not in the database cannot be stored */
    if (item->similar != NULL) {
        cJSON *names = cJSON_CreateArray();
        const cJSON *name =
            cJSON_IsArray(item->similar) ? item->similar->child : item->similar;
        while (names != NULL && name != NULL) {
            if (cJSON_IsString(name) &&
                librefish_db_resolve_fish_id(db, name->valuestring) >= 0) {
                cJSON_AddItemToArray(names,
                                     cJSON_CreateString(name->valuestring));
            }

            name = cJSON_IsArray(item->similar) ? name->next : NULL;
        }

        if (cJSON_GetArraySize(names) > 0) {
            cJSON_AddItemToObject(incoming, "similar_species", names);
        } else {
            cJSON_Delete(names);
        }
    }

    item->id = id;
    if (cJSON_Compare(stored, incoming, true)) {
        item->outcome = LIBREFISH_IMPORT_UNCHANGED;
    } else {
        item->outcome = LIBREFISH_IMPORT_CONFLICT;
        differing_keys(stored, incoming, item->differs, sizeof(item->differs));
    }

    cJSON_Delete(stored);
    cJSON_Delete(incoming);
    return true;
}

/**
 * @brief Makes an existing entry exactly what the file holds: every field
 *        starts as null (cleared), then the file's values go over them.
 *        Without any image in the file, the stored images are kept.
 * @param db   An open connection, inside the import's transaction.
 * @param item An item classified as different.
 * @return false after reporting an error.
 * @par Callers
 *      db.c: librefish_db_schema_check_status(), import.c: run_items()
 */
static bool overwrite(sqlite3 *db, const librefish_import_item_t *item)
{
    /* "Exactly what the file holds", built from parts that already exist:
     * start from the empty template, where every field is null (null
     * clears a field in an update), lay the file's values over it, and
     * send the result through the normal update. A field the file leaves
     * out stays null, so it is cleared: an overwrite is not a merge.
     * Two exceptions, on purpose:
     *   - no image key in the file at all: the template's image keys are
     *     removed, so the stored images are kept, not cleared;
     *   - a key that is not a field is copied in anyway, so the update
     *     reports it with its usual "unknown field" error. */
    cJSON *full = item->e != NULL ? librefish_db_entity_template(item->e)
                                  : librefish_db_build_template_json(db);
    if (full == NULL) {
        librefish_common_db_error(db,
                                  "failed to build the overwrite of %s '%s'",
                                  kind_of(item), name_of(item));
        return false;
    }

    if (!has_images(item->json)) delete_images(full);

    const cJSON *value = NULL;
    cJSON_ArrayForEach(value, item->json)
    {
        cJSON *copy = cJSON_Duplicate(value, true);
        if (cJSON_GetObjectItemCaseSensitive(full, value->string) != NULL) {
            cJSON_ReplaceItemInObjectCaseSensitive(full, value->string, copy);
        } else {
            /* Not a field: the update reports it */
            cJSON_AddItemToObject(full, value->string, copy);
        }
    }

    drop_photo_ids(full);

    bool ok =
        item->e != NULL
            ? librefish_input_update_entity_json(db, item->e, full, item->id)
            : librefish_input_update_fish_json(db, full, item->id);
    cJSON_Delete(full);
    return ok;
}

/**
 * @brief "entry already exists" or "entries already exist", by count.
 * @param count The number of entries.
 * @return The phrase.
 * @par Callers
 *      import.c: confirm_overwrites()
 */
static const char *entries_word(int count)
{
    return count == 1 ? "entry already exists" : "entries already exist";
}

/**
 * @brief Lists the conflicts (entries that exist with other data), warns
 *        that an overwrite is not a merge, and asks once for all of them.
 *        In JSON mode nobody can answer, so it refuses without --force.
 * @param items     The items.
 * @param count     The number of items.
 * @param conflicts How many are different.
 * @param force     true to overwrite without asking.
 * @return true to go ahead.
 * @par Callers
 *      import.c: run_items()
 */
static bool confirm_overwrites(const librefish_import_item_t *items, int count,
                               int conflicts, bool force)
{
    if (force) return true;

    int first = 0;
    while (items[first].outcome != LIBREFISH_IMPORT_CONFLICT)
        first++;

    if (output_json_mode()) {
        librefish_error(LIBREFISH_ERROR_DUPLICATE,
                        "%d %s with different data, first %s '%s' (%s)",
                        conflicts, entries_word(conflicts),
                        kind_of(&items[first]), name_of(&items[first]),
                        items[first].differs);
        librefish_error_hint(
            "--force overwrites them with exactly the file's data");
        return false;
    }

    /* On stderr, with the warnings and the question around it */
    sanitty_opts_t label = STYLE.label;
    sanitty_opts_t dim = STYLE.dim;
    label.stream = stderr;
    dim.stream = stderr;

    style_warning("%d %s with different data:\n", conflicts,
                  entries_word(conflicts));
    for (int i = 0; i < count; i++) {
        if (items[i].outcome != LIBREFISH_IMPORT_CONFLICT) continue;
        printty("  %s '%s'", label, kind_of(&items[i]), name_of(&items[i]));
        printty(" (%s %d) differs in: %s\n", dim, kind_of(&items[i]),
                items[i].id, items[i].differs);
    }

    style_warning(
        "overwriting is not a merge - each one becomes exactly what the file "
        "holds, and any fields the file leaves out are cleared\n");
    if (librefish_common_confirm("overwrite them?", false)) return true;

    librefish_error(LIBREFISH_ERROR_DUPLICATE,
                    "nothing was written: %d %s with different data", conflicts,
                    entries_word(conflicts));
    librefish_error_hint("--force overwrites them without asking");
    return false;
}

/**
 * @brief Writes a list of items all or nothing, in one transaction: new
 *        entries, then (after one confirmation) overwrites, then the
 *        similar_species links that need every fish to exist.
 * @param db         An open connection.
 * @param items      The items, in table order.
 * @param count      The number of items.
 * @param force      true to overwrite without asking.
 * @param check_only true for --check: do everything, then roll back.
 * @return false after reporting an error (nothing is written).
 * @par Callers
 *      import.c: librefish_import_items()
 */
static bool run_items(sqlite3 *db, librefish_import_item_t *items, int count,
                      bool force, bool check_only)
{
    /* Every import goes through these four phases, all inside ONE
     * transaction, so an import writes everything or nothing:
     *   1. classify() each item: a new name is written now, an existing
     *      one is compared and marked UNCHANGED or CONFLICT;
     *      (--check stops here and rolls everything back)
     *   2. confirm_overwrites(): one question for all the conflicts, or
     *      --force; in JSON mode, no --force means no;
     *   3. overwrite() each conflict: it becomes exactly the file's data;
     *   4. the held-back similar_species of every fish written in 1 or 3,
     *      now that every fish of the import exists.
     * Any failure rolls back to the state before the import. */
    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start a transaction");
        return false;
    }

    /* First every new entry is added and every other one compared, so
     * all the conflicts are known (and asked about) before any of them
     * is overwritten */
    int conflicts = 0;
    for (int i = 0; i < count; i++) {
        if (!classify(db, &items[i])) {
            if (items[i].source != NULL)
                librefish_error_source(items[i].source);
            librefish_db_rollback(db);
            return false;
        }

        if (items[i].outcome == LIBREFISH_IMPORT_CONFLICT) conflicts++;
    }

    /* A dry run (--check): phase 1 really wrote the new entries, because
     * classifying a later item needs them (a new fish linking to a new
     * lure of the same file). That makes the report exact rather than a
     * guess; rolling back now removes everything again. */
    if (check_only) {
        librefish_db_rollback(db);
        return true;
    }

    if (conflicts > 0 && !confirm_overwrites(items, count, conflicts, force)) {
        librefish_db_rollback(db);
        return false;
    }

    for (int i = 0; i < count; i++) {
        if (items[i].outcome != LIBREFISH_IMPORT_CONFLICT) continue;

        if (!overwrite(db, &items[i])) {
            if (items[i].source != NULL) {
                librefish_error_source(items[i].source);
            }

            librefish_db_rollback(db);
            return false;
        }

        items[i].outcome = LIBREFISH_IMPORT_OVERWRITTEN;
    }

    /* Last, the look-alikes: every fish of the import exists by now, so
     * a fish can name one that came later in the files */
    for (int i = 0; i < count; i++) {
        bool written = items[i].outcome == LIBREFISH_IMPORT_ADDED ||
                       items[i].outcome == LIBREFISH_IMPORT_OVERWRITTEN;
        if (items[i].e != NULL || items[i].similar == NULL || !written) {
            continue;
        }

        if (!librefish_input_write_similar(db, items[i].id, items[i].similar,
                                           true)) {
            if (items[i].source != NULL) {
                librefish_error_source(items[i].source);
            }

            librefish_db_rollback(db);
            return false;
        }
    }

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save the import");
        librefish_db_rollback(db);
        return false;
    }

    return true;
}

bool librefish_import_items(sqlite3 *db, librefish_import_item_t *items,
                            int count, bool force, bool check_only)
{
    /* This function is called by both run_import() and in add.c to
     * perform the detach, run, and reattach. */

    /* A fish's "similar_species" is held back from its JSON while it is
     * added or overwritten (it may name a fish that is not in yet), then
     * put back, so the caller's JSON is whole again */
    for (int i = 0; i < count; i++) {
        items[i].similar = NULL;
        if (items[i].e == NULL && cJSON_IsObject(items[i].json)) {
            items[i].similar = cJSON_DetachItemFromObjectCaseSensitive(
                items[i].json, "similar_species");
            if (cJSON_IsNull(items[i].similar)) {
                cJSON_Delete(items[i].similar);
                items[i].similar = NULL;
            }
        }
    }

    bool ok = run_items(db, items, count, force, check_only);

    /* Put every held-back list back, whatever happened. Detaching took it
     * out of the object and made it ours; the caller owns items[].json
     * and frees it with cJSON_Delete(), which only frees what is inside
     * the object. Without this, the lists would leak. */
    for (int i = 0; i < count; i++) {
        if (items[i].similar != NULL) {
            cJSON_AddItemToObject(items[i].json, "similar_species",
                                  items[i].similar);
            items[i].similar = NULL;
        }
    }

    return ok;
}

const char *librefish_import_outcome_word(librefish_import_outcome_t outcome)
{
    switch (outcome) {
    case LIBREFISH_IMPORT_ADDED:
        return "added";
    case LIBREFISH_IMPORT_UNCHANGED:
        return "unchanged";
    case LIBREFISH_IMPORT_OVERWRITTEN:
        return "overwrote";
    case LIBREFISH_IMPORT_CONFLICT:
        break;
    }

    return "conflict";
}

/* ---- The import command ---- */

/**
 * @brief Checks a bundle's schema version and keys, then adds its entries
 *        to the item list, in table order (shared tables before fish).
 * @param root     The bundle's JSON object.
 * @param source   The file name, for messages.
 * @param items    The item list.
 * @param count    The number of items so far; increased.
 * @param capacity The size of @p items.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: collect_items()
 */
static bool add_bundle_items(cJSON *root, const char *source,
                             librefish_import_item_t *items, int *count,
                             int capacity)
{
    /* This function adds a bundle's (top-level import) entries in table
     * order (families, genera, baits, lures, rods, then fish), because
     * a fish names its family and lures. If those come first in the same
     * transaction then the fish links to the bundle's versions, not to
     * emtpy name-only entries created in the moment. */
    const cJSON *version =
        cJSON_GetObjectItemCaseSensitive(root, "schema_version");
    if (version != NULL && (!cJSON_IsNumber(version) ||
                            version->valuedouble > LIBREFISH_SCHEMA_VERSION)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "the bundle was written for a newer database layout "
                        "(schema version %g)",
                        cJSON_IsNumber(version) ? version->valuedouble : 0.0);
        librefish_error_hint("update " PROGRAM_NAME " to import it");
        return false;
    }

    /* Every key must be known, so a typo is not silently skipped */
    const cJSON *member = NULL;
    cJSON_ArrayForEach(member, root)
    {
        bool known = strcmp(member->string, "schema_version") == 0 ||
                     strcmp(member->string, "fish") == 0;
        for (int i = 0; i < librefish_db_entity_count(); i++) {
            if (strcmp(member->string, librefish_db_entity_at(i)->plural) ==
                0) {
                known = true;
            }
        }

        if (!known) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "unknown key detected in bundle: %s",
                            member->string);
            librefish_error_hint("a bundle holds schema_version, families, "
                                 "genera, baits, lures, rods and fish");
            return false;
        }
    }

    for (int t = 0; t <= librefish_db_entity_count(); t++) {
        const librefish_entity_t *e =
            t < librefish_db_entity_count() ? librefish_db_entity_at(t) : NULL;
        const char *key = e != NULL ? e->plural : "fish";
        cJSON *list = cJSON_GetObjectItemCaseSensitive(root, key);
        if (list == NULL) continue;

        if (!cJSON_IsArray(list)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "'%s' in a bundle expects a list", key);
            return false;
        }

        cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, list)
        {
            if (*count >= capacity) return false;
            librefish_import_item_t *item = &items[*count];
            item->e = e;
            item->json = entry;
            item->source = source;
            item->in_bundle = true;
            (*count)++;
        }
    }

    return true;
}

/**
 * @brief How many items a file holds: 1 for a single entry, the sum of the
 *        list sizes for a bundle.
 * @param root The file's JSON.
 * @return The count.
 * @par Callers
 *      import.c: run_import()
 */
static int item_count(const cJSON *root)
{
    if (!librefish_common_is_bundle(root)) return 1;

    int count = 0;
    const cJSON *member = NULL;
    cJSON_ArrayForEach(member, root)
    {
        if (cJSON_IsArray(member)) count += cJSON_GetArraySize(member);
    }

    return count;
}

/**
 * @brief Prints what --check found: the counts per table and outcome, then
 *        every conflict with the fields that differ. Nothing was written.
 * @param items The items.
 * @param count The number of items.
 * @par Callers
 *      import.c: run_import()
 */
static void report_check(const librefish_import_item_t *items, int count)
{
    counts_t counts;
    memset(&counts, 0, sizeof(counts));
    int conflicts[LIBREFISH_TABLES_MAX + 1] = {0};
    int fish_slot = librefish_db_entity_count();
    int conflict_total = 0;

    for (int i = 0; i < count; i++) {
        int s = slot(items[i].e);
        if (items[i].outcome == LIBREFISH_IMPORT_ADDED) {
            counts.added[s]++;
        }

        if (items[i].outcome == LIBREFISH_IMPORT_UNCHANGED) {
            counts.unchanged[s]++;
        }

        if (items[i].outcome == LIBREFISH_IMPORT_CONFLICT) {
            conflicts[s]++;
            conflict_total++;
        }
    }

    const char *kinds[] = {"would_add", "unchanged", "conflicts"};
    const char *labels[] = {"would add", "unchanged", "conflicts"};
    const int *numbers[] = {counts.added, counts.unchanged, conflicts};

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "checked");
        for (int k = 0; k < 3; k++) {
            cJSON *by_table = cJSON_AddObjectToObject(result, kinds[k]);
            cJSON_AddNumberToObject(by_table, "fish", numbers[k][fish_slot]);
            for (int t = 0; t < fish_slot; t++) {
                cJSON_AddNumberToObject(
                    by_table, librefish_db_entity_at(t)->plural, numbers[k][t]);
            }
        }

        cJSON *list = cJSON_AddArrayToObject(result, "conflict_list");
        for (int i = 0; i < count; i++) {
            if (items[i].outcome != LIBREFISH_IMPORT_CONFLICT) continue;
            cJSON *entry = cJSON_CreateObject();
            cJSON_AddStringToObject(entry, "type", kind_of(&items[i]));
            cJSON_AddStringToObject(entry, "name", name_of(&items[i]));
            cJSON_AddNumberToObject(entry, "id", items[i].id);
            cJSON_AddStringToObject(entry, "differs", items[i].differs);
            cJSON_AddItemToArray(list, entry);
        }

        output_json(result);
        cJSON_Delete(result);
        return;
    }

    printty("check only, nothing was written\n", STYLE.heading);
    for (int k = 0; k < 3; k++) {
        char line[512] = "";
        size_t used = 0;

        for (int t = 0; t <= fish_slot; t++) {
            int n_entries = numbers[k][t];
            if (n_entries == 0) continue;

            const char *word = "fish";
            if (t < fish_slot) {
                const librefish_entity_t *e = librefish_db_entity_at(t);
                word = n_entries == 1 ? e->noun : e->plural;
            }

            int n = snprintf(line + used, sizeof(line) - used, "%s%d %s",
                             used > 0 ? ", " : "", n_entries, word);
            if (n < 0 || (size_t)n >= sizeof(line) - used) break;
            used += (size_t)n;
        }

        printty("  %-10s ", STYLE.label, labels[k]);
        printty("%s\n", STYLE.value, used > 0 ? line : "none");
    }

    for (int i = 0; i < count; i++) {
        if (items[i].outcome != LIBREFISH_IMPORT_CONFLICT) continue;
        printty("    %s '%s'", STYLE.value, kind_of(&items[i]),
                name_of(&items[i]));
        printty(" (%s %d) differs in: %s\n", STYLE.dim, kind_of(&items[i]),
                items[i].id, items[i].differs);
    }

    if (conflict_total > 0) {
        printty("import would ask before overwriting %s (or overwrite with "
                "--force)\n",
                STYLE.dim, conflict_total == 1 ? "it" : "them");
    }
}

/**
 * @brief Prints the result of an import: for plain fish files one line per
 *        file, otherwise the counts per table and outcome (or the JSON
 *        form of either).
 * @param items      The items.
 * @param count      The number of items.
 * @param any_bundle true when a file was a bundle.
 * @par Callers
 *      check.c: librefish_command_check(),
 *      common.c: librefish_common_db_error(), db_check.c: add_list(),
 *      db_check.c: librefish_db_check(), import.c: run_import()
 */
static void report(const librefish_import_item_t *items, int count,
                   bool any_bundle)
{
    if (!any_bundle) {
        /* Fish files only, one line per file, or {"result", "id"/"ids"} */
        if (output_json_mode()) {
            const char *action =
                librefish_import_outcome_word(items[0].outcome);
            for (int i = 1; i < count; i++) {
                if (items[i].outcome != items[0].outcome) action = "imported";
            }

            if (count == 1 && items[0].e != NULL) {
                librefish_common_report_entity_written(action, items[0].e->noun,
                                                       items[0].id);
                return;
            }

            if (count == 1) {
                librefish_common_report_written(action, items[0].id);
                return;
            }

            cJSON *result = cJSON_CreateObject();
            cJSON_AddStringToObject(result, "result", action);
            if (items[0].e != NULL) {
                cJSON_AddStringToObject(result, "type", items[0].e->noun);
            }

            cJSON *ids = cJSON_AddArrayToObject(result, "ids");
            for (int i = 0; i < count; i++) {
                cJSON_AddItemToArray(ids, cJSON_CreateNumber(items[i].id));
            }

            output_json(result);
            cJSON_Delete(result);
            return;
        }

        for (int i = 0; i < count; i++) {
            const char *word = librefish_import_outcome_word(items[i].outcome);
            if (items[i].e == NULL) {
                librefish_common_report_written_from_file(word, items[i].id,
                                                          items[i].source);
            } else {
                printty("%s %s %s %d '%s' from file: %s\n", STYLE.success,
                        style_glyph(STYLE.ok, stdout), word, items[i].e->noun,
                        items[i].id, name_of(&items[i]), items[i].source);
            }
        }

        return;
    }

    counts_t counts;
    memset(&counts, 0, sizeof(counts));
    int fish_slot = librefish_db_entity_count();

    for (int i = 0; i < count; i++) {
        int s = slot(items[i].e);
        if (items[i].outcome == LIBREFISH_IMPORT_ADDED) {
            counts.added[s]++;
        }

        if (items[i].outcome == LIBREFISH_IMPORT_UNCHANGED) {
            counts.unchanged[s]++;
        }

        if (items[i].outcome == LIBREFISH_IMPORT_OVERWRITTEN) {
            counts.overwritten[s]++;
        }
    }

    const char *kinds[] = {"added", "unchanged", "overwritten"};
    const int *numbers[] = {counts.added, counts.unchanged, counts.overwritten};

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "imported");
        cJSON *ids = cJSON_AddArrayToObject(result, "fish_ids");
        for (int i = 0; i < count; i++) {
            if (items[i].e == NULL) {
                cJSON_AddItemToArray(ids, cJSON_CreateNumber(items[i].id));
            }
        }

        for (int k = 0; k < 3; k++) {
            cJSON *by_table = cJSON_AddObjectToObject(result, kinds[k]);
            cJSON_AddNumberToObject(by_table, "fish", numbers[k][fish_slot]);
            for (int t = 0; t < fish_slot; t++) {
                cJSON_AddNumberToObject(
                    by_table, librefish_db_entity_at(t)->plural, numbers[k][t]);
            }
        }

        output_json(result);
        cJSON_Delete(result);
        return;
    }

    /* "added 2 fish, 3 lures" - only the counts that are not 0 */
    for (int k = 0; k < 3; k++) {
        char line[512] = "";
        size_t used = 0;

        for (int t = 0; t <= fish_slot; t++) {
            int n_entries = numbers[k][t];
            if (n_entries == 0 || used >= sizeof(line)) continue;

            const char *word = "fish";
            if (t < fish_slot) {
                const librefish_entity_t *e = librefish_db_entity_at(t);
                word = n_entries == 1 ? e->noun : e->plural;
            }

            int n = snprintf(line + used, sizeof(line) - used, "%s%d %s",
                             used > 0 ? ", " : "", n_entries, word);
            if (n < 0 || (size_t)n >= sizeof(line) - used) break;
            used += (size_t)n;
        }

        if (used > 0) {
            printty("%s %s %s\n", STYLE.success, style_glyph(STYLE.ok, stdout),
                    kinds[k], line);
        }
    }
}

/** @brief What the files of one import must be. */
typedef enum {
    FILES_BUNDLES, /* 'librefish import': bundles only */
    FILES_ENTRIES /* '<table> import': entries of one table */
} files_kind_t;

/**
 * @brief Reads one import file ("-" is standard input) as JSON.
 * @param path The file.
 * @return A new JSON value (an object, or a list for entry files), or NULL
 *         after reporting an error.
 * @par Callers
 *      import.c: run_import()
 */
static cJSON *read_import_file(const char *path)
{
    /* This function reads stdin or a path and parses it, an entry file
     * may be a list of objects, not just one object. */
    bool from_stdin = strcmp(path, "-") == 0;
    const char *source = from_stdin ? "standard input" : path;
    char *text = from_stdin ? librefish_util_read_text_stdin()
                            : librefish_util_read_text_file(path);

    if (text == NULL) {
        librefish_common_file_error(errno, "cannot read %s", source);
        return NULL;
    }

    cJSON *root = cJSON_Parse(text);
    free(text);

    if (cJSON_IsArray(root)) return root;

    if (!cJSON_IsObject(root)) {
        cJSON_Delete(root);
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "not a valid JSON object or list: %s", source);
        return NULL;
    }

    if (root->child == NULL) {
        cJSON_Delete(root);
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "file contains no fields: %s", source);
        return NULL;
    }

    return root;
}

/**
 * @brief Turns the files into the list of items to write, checking that
 *        each file is the kind this command takes (bundles for 'librefish
 *        import', entries of one table for '\<table\> import').
 * @param roots    The parsed files.
 * @param paths    Their paths, for messages.
 * @param files    The number of files.
 * @param kind     What the files must be.
 * @param e        The table for entry files (NULL is fish).
 * @param items    The item list.
 * @param count    Receives the number of items.
 * @param capacity The size of @p items.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: run_import()
 */
static bool collect_items(cJSON **roots, const char **paths, int files,
                          files_kind_t kind, const librefish_entity_t *e,
                          librefish_import_item_t *items, int *count,
                          int capacity)
{
    /* This function turns the parsed files into one flat items array
     * since the top-level 'import' command only allows full bundles but
     * entity-level import takes tables entries only. No half-imports are
     * allowed to happen. */
    const char *noun = e != NULL ? e->noun : "fish";

    for (int i = 0; i < files; i++) {
        bool bundle =
            cJSON_IsObject(roots[i]) && librefish_common_is_bundle(roots[i]);

        if (kind == FILES_BUNDLES) {
            if (!bundle) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "not a bundle: %s", paths[i]);
                librefish_error_hint(
                    "a fish file goes to '" PROGRAM_NAME
                    " fish import', a rod, lure or bait file to '" PROGRAM_NAME
                    " <table> import'");
                librefish_error_source(paths[i]);
                return false;
            }

            if (!add_bundle_items(roots[i], paths[i], items, count, capacity)) {
                librefish_error_source(paths[i]);
                return false;
            }

            continue;
        }

        if (bundle) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "%s is a bundle, not a %s file", paths[i], noun);
            librefish_error_hint(
                "import a bundle with '" PROGRAM_NAME " import %s'", paths[i]);
            librefish_error_source(paths[i]);
            return false;
        }

        /* One entry, or a list of entries */
        cJSON *entry = cJSON_IsArray(roots[i]) ? roots[i]->child : roots[i];
        while (entry != NULL && *count < capacity) {
            items[*count].e = e;
            items[*count].json = entry;
            items[*count].source = paths[i];
            (*count)++;
            entry = cJSON_IsArray(roots[i]) ? entry->next : NULL;
        }
    }

    return true;
}

/**
 * @brief Runs either import command: parses the options (--check), reads
 *        every file, collects the items, writes them all or nothing, and
 *        reports.
 * @param argc  The arguments (argv[0] is the command word).
 * @param argv  The arguments.
 * @param db_path The database path.
 * @param force true to overwrite without asking.
 * @param kind  Bundles, or entries of one table.
 * @param table The table for entry files (NULL is fish).
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      import.c: librefish_command_import(),
 *      import.c: librefish_command_import_entries()
 */
static int run_import(int argc, const char **argv, const char *db_path,
                      bool force, files_kind_t kind,
                      const librefish_entity_t *table)
{
    /* This function is the entry point for both import commands, and
     * 'kind' differentiates them. It reads every file, collects the
     * items, calls librefish_import_items(), and reports. It returns the
     * exit code that main() needs. */
    int check_flag = 0;
    const char *noun = table != NULL ? table->noun : "fish";

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_BOOLEAN(0, "check", &check_flag, HELP_OPT_CHECK, NULL, 0, 0),
        OPT_END(),
    };

    char example_a[160];
    char example_b[160];
    char epilog[512];

    if (kind == FILES_BUNDLES) {
        snprintf(epilog, sizeof(epilog),
                 "\nExamples:\n"
                 "  " PROGRAM_NAME " import librefish.json --check\n"
                 "  " PROGRAM_NAME " --force import librefish.json\n");
    } else {
        snprintf(example_a, sizeof(example_a),
                 "  " PROGRAM_NAME " %s import %s.json\n", noun,
                 table != NULL ? table->noun : "striper");
        snprintf(example_b, sizeof(example_b),
                 "  " PROGRAM_NAME " %s import a.json b.json --check\n", noun);
        snprintf(epilog, sizeof(epilog), "\nExamples:\n%s%s", example_a,
                 example_b);
    }

    librefish_help_t help;
    if (kind == FILES_BUNDLES) {
        librefish_help_prepare_command(&help, "import");
    } else {
        librefish_help_prepare_verb(&help, "import", table);
    }

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining < 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "no file name provided for import");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    sqlite3 *db = NULL;
    librefish_import_item_t *items = NULL;
    int count = 0;
    int capacity = 0;

    /* Every file is read before anything is written */
    cJSON **roots = calloc((size_t)remaining, sizeof(*roots));
    if (roots == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY, "out of memory");
        return EXIT_FAILURE;
    }

    for (int i = 0; i < remaining; i++) {
        roots[i] = read_import_file(argv[i]);
        if (roots[i] == NULL) {
            librefish_error_source(argv[i]);
            goto cleanup;
        }

        capacity += cJSON_IsArray(roots[i]) ? cJSON_GetArraySize(roots[i])
                                            : item_count(roots[i]);
    }

    /* calloc: every item starts with no table, id 0, outcome 0 */
    items = calloc((size_t)(capacity > 0 ? capacity : 1), sizeof(*items));
    if (items == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY, "out of memory");
        goto cleanup;
    }

    if (!collect_items(roots, argv, remaining, kind, table, items, &count,
                       capacity))
        goto cleanup;

    if (count == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "nothing to import (files hold no entries)");
        goto cleanup;
    }

    db = librefish_common_open_db(db_path, LIBREFISH_OPEN_WRITE);
    if (db == NULL) goto cleanup;

    if (!librefish_import_items(db, items, count, force, check_flag != 0))
        goto cleanup;

    if (check_flag) {
        report_check(items, count);
    } else {
        report(items, count, kind == FILES_BUNDLES);
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    for (int i = 0; i < remaining; i++)
        cJSON_Delete(roots[i]);
    free(roots);
    free(items);
    return rc;
}

int librefish_command_import(int argc, const char **argv, const char *db_path,
                             bool force)
{
    return run_import(argc, argv, db_path, force, FILES_BUNDLES, NULL);
}

int librefish_command_import_entries(const librefish_entity_t *table, int argc,
                                     const char **argv, const char *db_path,
                                     bool force)
{
    return run_import(argc, argv, db_path, force, FILES_ENTRIES, table);
}
