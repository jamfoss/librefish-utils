/**
 * @file db.h
 * @brief The SQLite layer: opening database files, the schema, and reading
 *        and writing fish (db.c), the shared tables (db_entity.c), images
 *        (db_images.c) and the database check (db_check.c). The only part of
 *        the program that runs SQL.
 *
 * The sections below follow db.c, in the same order and with the same
 * names: files and transactions, the schema, schema questions, rows of any
 * table, reading fish, writing fish, look-alike links. Then the database
 * check, the shared tables and the images, each in its own file.
 *
 * Conventions every function follows:
 * - It never prints. On failure it returns false, -1 or NULL and leaves
 *   the reason in SQLite (sqlite3_errmsg()); the command layer reports it
 *   with librefish_common_db_error(). With --debug, the SQL and failures
 *   are traced through printty_debug().
 * - Values are always bound with '?'. The only names put into SQL text are
 *   the program's own table and column names, checked against a fixed list
 *   or the live schema first.
 * - Functions that return a cJSON value return a new value the caller
 *   frees with cJSON_Delete().
 */

#ifndef LIBREFISH_DB_H
#define LIBREFISH_DB_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "../vendor/sqlite3.h"
#include "../vendor/cJSON.h"

/*
 * ======================================================= Limits and types
 */

/** @brief The longest text value accepted for one field, in bytes (64 KiB). */
#define LIBREFISH_TEXT_MAX (64 * 1024)

/** @brief The longest name of a shared entry, in bytes. */
#define LIBREFISH_NAME_MAX 127

/** @brief The version of the table layout this program creates and expects.
 *
 * Stored in the db_info table by librefish_db_schema_init(). It increases
 * whenever a table or column is added, removed or changed, so a program or
 * script can tell which layout a database file was built with.
 */
#define LIBREFISH_SCHEMA_VERSION 1

/**
 * @brief Whether a database file already has tables. Three states, not a
 *        bool: a failed check must be treated as "present" (the safe side).
 */
typedef enum {
    TABLES_PRESENT,
    TABLES_ABSENT,
    TABLES_CHECK_FAILED
} table_check_result_t;

/** @brief The storage type of a column, used to bind a value correctly. */
typedef enum {
    FIELD_TYPE_INTEGER,
    FIELD_TYPE_REAL,
    FIELD_TYPE_TEXT,
    FIELD_TYPE_BLOB,
    FIELD_TYPE_UNKNOWN
} field_type_t;

/**
 * @brief One column and the value to store in it, already converted to the
 *        column's type. Only the member matching @c type is used.
 */
typedef struct {
    char column[128]; /**< the column name */
    const char *text_value; /* points at the caller's text, not owned */
    field_type_t type; /**< which value member is used */
    long int_value; /**< INTEGER value */
    double real_value; /**< REAL value */
    unsigned char *blob_value; /**< BLOB bytes (not owned) */
    size_t blob_size; /**< BLOB size in bytes */
} resolved_field_t;

/**
 * @brief A circle on the map where a fish is found. Range rules (latitude
 *        -90..90, longitude -180..180, radius > 0) are CHECK constraints in
 *        the schema.
 */
typedef struct {
    double latitude; /**< degrees, -90 to 90 */
    double longitude; /**< degrees, -180 to 180 */
    double radius_meters; /**< radius in meters, over 0 */
    char label[128]; /**< a place name, or "" for none */
    char country[128]; /**< a country, or "" for none */
} geo_area_t;

/** @brief One field of a shared table (every column but id and name). */
typedef struct {
    const char *name; /**< the column name */
    field_type_t type; /**< its storage type */
} librefish_entity_field_t;

/**
 * @brief How one shared table (family, genus, bait, lure, rod) is stored
 *        and linked to fish. The rows are ENTITIES[] in db_entity.c.
 */
typedef struct {
    const char *noun; /**< command word: "lure" */
    const char *plural; /**< also accepted, and the bundle key: "lures" */
    const char *table; /**< SQL table: "lures" */
    const char *fish_key; /**< key in fish JSON: "lures", or "family" */
    const char *link_table; /**< "fish_lures"; NULL when the fish table
                                 holds the id itself (family_id) */
    const char *link_column; /**< "lure_id": the id column in the link
                                  table, or the fish column "family_id" */
    const char *image_column; /**< owner column in images, NULL: no images */
    const librefish_entity_field_t
        *fields; /**< its fields (every column but id and name) */
    int field_count; /**< the number of fields */
} librefish_entity_t;

/** @brief What one 'fish list --where' filter compares. */
typedef enum {
    LIBREFISH_FILTER_VALUE, /**< a column against a value: column op value */
    LIBREFISH_FILTER_CONTAINS, /**< a free text column holds the text, any case
                                */
    LIBREFISH_FILTER_MONTH, /**< active_months has the month (1-12) */
    LIBREFISH_FILTER_LINKED /**< linked to the shared entry with this name */
} librefish_filter_kind_t;

/**
 * @brief One --where filter, already checked by the command layer (list.c):
 *        the column, operator and value are known to be valid.
 */
typedef struct {
    librefish_filter_kind_t kind; /**< what is compared */
    char column[64]; /**< the fish column (VALUE, CONTAINS) */
    const librefish_entity_t *entity; /**< the shared table (LINKED) */
    char op[3]; /**< "=", "!=", "<", "<=", ">", ">=" */
    const char *text; /**< a text value, or NULL for a number */
    double number; /**< a number value (when text is NULL) */
} librefish_filter_t;

/*
 * ======================================= Files, connections, transactions
 */

/**
 * @brief Checks whether a file can be opened for reading (a filesystem
 *        check, not a database one).
 * @param path The path.
 * @return true when it opens; false when it does not exist, cannot be read,
 *         or @p path is NULL or empty.
 * @par Callers
 *      common.c: librefish_common_open_db(),
 *      init.c: librefish_command_init()
 */
bool librefish_db_file_exists(const char *path);

/**
 * @brief A file's size in bytes (a filesystem check, not a database one).
 * @param path The path.
 * @return The size, or -1 when it cannot be opened or measured.
 * @par Callers
 *      meta.c: librefish_command_meta()
 */
long librefish_db_file_size(const char *path);

/**
 * @brief Opens a database file, turns on foreign keys and sets a 5 second
 *        busy timeout.
 *
 * Foreign keys are off by default in every new SQLite connection (the
 * setting is not stored in the file), so this does it every time.
 *
 * @param path      The database file.
 * @param create    true to create the file when it does not exist (init).
 * @param read_only true to open read-only: SQLite then refuses every write,
 *                  and a file the user cannot write can still be read.
 * @return A new connection to close with librefish_db_close(), or NULL
 *         (empty path, cannot open, or foreign keys could not be enabled).
 * @par Callers
 *      common.c: librefish_common_open_db()
 */
sqlite3 *librefish_db_open(const char *path, bool create, bool read_only);

/**
 * @brief Closes a connection from librefish_db_open().
 * @param db The connection; NULL does nothing.
 * @par Callers
 *      17 functions in 14 files: add.c, check.c, common.c, delete.c,
 *      export.c, help_more.c, import.c, init.c, list.c, meta.c, modify.c,
 *      search.c, template.c, view.c
 */
void librefish_db_close(sqlite3 *db);

/**
 * @brief Starts a transaction ("SAVEPOINT librefish"): every write after it
 *        is kept or undone together.
 *
 * Savepoints nest, so a bundle import can wrap many entries in one
 * transaction while each entry also begins and commits its own.
 *
 * @param db An open connection.
 * @return true on success; false on failure (SQLite keeps the reason).
 * @par Callers
 *      import.c: run_items(), init.c: librefish_command_init(),
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: librefish_input_update_fish_json()
 */
bool librefish_db_begin(sqlite3 *db);

/**
 * @brief Keeps every write since the matching librefish_db_begin()
 *        ("RELEASE librefish"; releasing the outermost savepoint commits).
 *
 * Can fail even when every write succeeded, e.g. when another process
 * holds the database longer than the busy timeout, or the disk is full.
 * The transaction then stays open: the caller must roll it back.
 *
 * @param db An open connection with an open transaction.
 * @return true on success; false on failure (SQLite keeps the reason).
 * @par Callers
 *      import.c: run_items(), init.c: librefish_command_init(),
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: librefish_input_update_fish_json()
 */
bool librefish_db_commit(sqlite3 *db);

/**
 * @brief Undoes every write since the matching librefish_db_begin() and
 *        closes that savepoint.
 *
 * This replaces the error SQLite remembers, so report the reason for a
 * failure (librefish_common_db_error()) before calling it.
 *
 * @param db An open connection with an open transaction.
 * @par Callers
 *      import.c: run_items(), init.c: librefish_command_init(),
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_add_fish_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: librefish_input_update_fish_json()
 */
void librefish_db_rollback(sqlite3 *db);

/*
 * ========================================== Schema, creating, and version
 */

/**
 * @brief Creates every LibreFish table and records the schema version
 *        (LIBREFISH_SCHEMA_VERSION) in db_info.
 *
 * Run it on an empty database only (check with
 * librefish_db_schema_check_status() first), inside a transaction, so a
 * failure leaves no half-made tables behind.
 *
 * @param db An open connection to an empty database.
 * @return true on success; false on failure (SQLite keeps the reason).
 * @par Callers
 *      init.c: librefish_command_init()
 */
bool librefish_db_schema_init(sqlite3 *db);

/**
 * @brief Reads the schema version a database was built with.
 * @param db An open connection.
 * @return The version from db_info; 0 when db_info has no row; -1 on
 *         failure, including a database with no db_info table (not a
 *         LibreFish database).
 * @par Callers
 *      common.c: check_schema_version(), meta.c: librefish_command_meta()
 */
int librefish_db_schema_version(sqlite3 *db);

/**
 * @brief Checks whether a database already has tables, before init
 *        replaces it.
 * @param db An open connection.
 * @return TABLES_PRESENT, TABLES_ABSENT, or TABLES_CHECK_FAILED when the
 *         check itself failed (treat it as TABLES_PRESENT).
 * @par Callers
 *      init.c: librefish_command_init()
 */
table_check_result_t librefish_db_schema_check_status(sqlite3 *db);

/*
 * ======================================== Schema questions (no fish data)
 */

/**
 * @brief The declared type of a fish column, so a value can be bound with
 *        the right type.
 * @param db    An open connection.
 * @param field The column name.
 * @return FIELD_TYPE_INTEGER, FIELD_TYPE_REAL or FIELD_TYPE_TEXT, or
 *         FIELD_TYPE_UNKNOWN for a name that is not a column (or on failure).
 * @par Callers
 *      input.c: check_field_name(), list.c: parse_where()
 */
field_type_t librefish_db_field_type(sqlite3 *db, const char *field);

/**
 * @brief Checks whether a name is a column of the fish table, from the live
 *        schema (PRAGMA table_info).
 * @param db    An open connection.
 * @param field The name to check.
 * @return true when the fish table has that column.
 * @par Callers
 *      db.c: librefish_db_list_field_is_valid(),
 *      db.c: librefish_db_search(), input.c: add_clear(),
 *      input.c: check_field_name(), list.c: parse_where(),
 *      search.c: librefish_command_search()
 */
bool librefish_db_field_is_valid(sqlite3 *db, const char *field);

/**
 * @brief Tells whether a fish field is an image slot ("thumbnail" or
 *        "primary_photo").
 * @param field The field name; may be NULL.
 * @return true for an image slot.
 * @par Callers
 *      db.c: librefish_db_list_field_is_valid()
 */
bool librefish_db_field_is_image(const char *field);

/**
 * @brief Checks a name given to --fields: a fish column, or an image slot
 *        (listed by its file name).
 * @param db    An open connection.
 * @param field The name.
 * @return true when it can be listed.
 * @par Callers
 *      common.c: librefish_common_check_fields(), db.c: csv_to_columns()
 */
bool librefish_db_list_field_is_valid(sqlite3 *db, const char *field);

/**
 * @brief Tells whether a fish field is stored in another table as a list
 *        (baits, lures, rods, geo) instead of a fish column.
 * @param field The field name.
 * @return true for a list stored elsewhere.
 * @par Callers
 *      input.c: add_json()
 */
bool librefish_db_field_is_relationship(const char *field);

/**
 * @brief Counts the columns of the fish table, id included.
 * @param db An open connection.
 * @return The number of columns, or -1 on failure.
 * @par Callers
 *      (none: not called anywhere)
 *
int librefish_db_field_count(sqlite3 *db);
 */

/**
 * @brief Counts the tables in the database.
 * @param db An open connection.
 * @return The number of tables, or -1 on failure.
 * @par Callers
 *      meta.c: librefish_command_meta()
 */
int librefish_db_table_count_all(sqlite3 *db);

/**
 * @brief Counts the rows of one table.
 * @param db    An open connection.
 * @param table A table name from the fixed list of data tables (baits,
 *              families, fish, genera, geo_areas, images, lures, rods); any
 *              other name is refused before it reaches SQL.
 * @return The row count, or -1 on failure or for a name not on the list.
 * @par Callers
 *      meta.c: librefish_command_meta()
 */
int librefish_db_table_count_entries(sqlite3 *db, const char *table);

/**
 * @brief Lists every table of the database, in name order.
 * @param db An open connection.
 * @return A new array of {"table_name": position} objects (position counts
 *         from 1 in name order; it is not a row count), or NULL on failure.
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
cJSON *librefish_db_list_tables(sqlite3 *db);

/**
 * @brief Lists every column of the fish table with its declared type, from
 *        the live schema.
 * @param db An open connection.
 * @return A new array of {"column": "TYPE"} objects, or NULL on failure.
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
cJSON *librefish_db_list_fields(sqlite3 *db);

/**
 * @brief Builds an empty fish to fill in: every writable column from the
 *        live schema, plus family, genus, baits, lures, rods,
 *        similar_species, geo and the image fields, all null.
 * @param db An open connection.
 * @return A new object, or NULL on failure.
 * @par Callers
 *      add.c: librefish_command_add(), import.c: overwrite(),
 *      template.c: librefish_command_template()
 */
cJSON *librefish_db_build_template_json(sqlite3 *db);

/*
 * ====================================================== Rows of any table
 */

/**
 * @brief Adds every column of the current result row to a JSON object,
 *        under its column name: integers and reals as numbers, text as
 *        strings, NULL as null; BLOB columns are skipped.
 * @param stmt      A statement positioned on a row (sqlite3_step() returned
 *                  SQLITE_ROW).
 * @param row       The object to add to.
 * @param skip_null true to leave out NULL columns entirely.
 * @par Callers
 *      db.c: add_relationships_to_json(), db.c: librefish_db_get_fish(),
 *      db.c: librefish_db_list(), db.c: librefish_db_search(),
 *      db_check.c: collect(), db_entity.c: librefish_db_entity_get(),
 *      db_entity.c: librefish_db_entity_list(),
 *      db_entity.c: librefish_db_entity_search()
 */
void librefish_db_row_to_json(sqlite3_stmt *stmt, cJSON *row, bool skip_null);

/**
 * @brief Inserts one row into a table, binding every value.
 * @param db          An open connection.
 * @param table       The table: one of the program's own names, never user
 *                    text.
 * @param fields      The columns (checked against the schema already) and
 *                    their values; a text value over LIBREFISH_TEXT_MAX is
 *                    refused.
 * @param field_count The number of entries in @p fields.
 * @param stamp_dates true to also set date_added and date_updated (fish).
 * @return true on success (the new id is sqlite3_last_insert_rowid());
 *         false on failure (SQLite keeps the reason).
 * @par Callers
 *      db.c: librefish_db_add_fish(),
 *      input.c: librefish_input_add_entity_json()
 */
bool librefish_db_insert_row(sqlite3 *db, const char *table,
                             const resolved_field_t *fields, int field_count,
                             bool stamp_dates);

/**
 * @brief Changes one row: sets @p fields and sets @p null_columns to NULL.
 * @param db           An open connection.
 * @param table        The table: one of the program's own names.
 * @param fields       The columns and new values.
 * @param field_count  The number of entries in @p fields.
 * @param null_columns The columns to clear.
 * @param null_count   The number of entries in @p null_columns.
 * @param id           The row.
 * @param stamp_dates  true to also set date_updated (fish).
 * @return true on success, false on failure (SQLite keeps the reason).
 * @par Callers
 *      db.c: librefish_db_update_fish(),
 *      input.c: librefish_input_update_entity_json()
 */
bool librefish_db_update_row(sqlite3 *db, const char *table,
                             const resolved_field_t *fields, int field_count,
                             char null_columns[][128], int null_count, int id,
                             bool stamp_dates);

/*
 * ====================================================== Reading fish data
 */

/**
 * @brief Finds a fish by id (all digits) or by scientific name (exact).
 * @param db         An open connection.
 * @param identifier "3", or "Micropterus salmoides".
 * @return The fish's id, or -1 when no fish matches or the query fails
 *         (tell them apart with librefish_common_db_status()).
 * @par Callers
 *      common.c: librefish_common_resolve_fish(), import.c: classify(),
 *      import.c: look_up(), input.c: librefish_input_write_similar()
 */
int librefish_db_resolve_fish_id(sqlite3 *db, const char *identifier);

/**
 * @brief Builds one fish's complete JSON, as view, export and the editor
 *        use it: its columns, "family" and "genus" by name, active_months as
 *        a list, its baits, lures, rods, similar species and geo areas, and
 *        its images. id and the two dates are left out.
 * @param db            An open connection.
 * @param fish_id       The fish.
 * @param skip_null     true to leave out NULL and empty values.
 * @param include_image true to include image data (base64); otherwise
 *                      images carry their name and type only.
 * @return A new object, or NULL when there is no such fish or the query
 *         fails.
 * @par Callers
 *      common.c: librefish_common_build_bundle(),
 *      delete.c: librefish_command_delete(),
 *      export.c: librefish_command_export(), import.c: classify(),
 *      modify.c: librefish_command_modify(),
 *      view.c: librefish_command_view()
 */
cJSON *librefish_db_get_fish(sqlite3 *db, int fish_id, bool skip_null,
                             bool include_image);

/**
 * @brief Lists fish, optionally only some columns, and only the fish that
 *        match every filter.
 *
 * The full listing (no @p fields) also adds each fish's relationships and
 * image names (never image data).
 *
 * @param db           An open connection.
 * @param fields       Comma-separated columns as given to --fields, "all",
 *                     or NULL for every column.
 * @param skip_null    true to leave out NULL values.
 * @param filters      The filters, all of which must match, or NULL.
 * @param filter_count The number of entries in @p filters.
 * @return A new array of rows, or NULL on an invalid column name, a
 *         statement too long to build, or a failed query.
 * @par Callers
 *      common.c: librefish_common_build_bundle(),
 *      list.c: librefish_command_list(),
 *      list.c: librefish_command_list_all()
 */
cJSON *librefish_db_list(sqlite3 *db, const char *fields, bool skip_null,
                         const librefish_filter_t *filters, int filter_count);

/**
 * @brief Finds fish whose names or description match a pattern, or whose
 *        one field (--limit) does.
 *
 * Without @p search_field the pattern is matched against common_name,
 * scientific_name and description. With "family" or "genus" the pattern is
 * the family's or genus's name (or id), matched exactly.
 *
 * @param db             An open connection.
 * @param keywords       A GLOB pattern ("*bass*", case sensitive), or with
 *                       @p disable_glob plain text found anywhere, in any
 *                       case (LIKE '%text%').
 * @param search_field   One fish column, "family" or "genus", or NULL.
 * @param display_fields Comma-separated columns to return, or NULL for the
 *                       defaults (id, both names, description, with
 *                       relationships when @p search_field is NULL too).
 * @param disable_glob   true for plain-text matching (-G).
 * @param skip_null      true to leave out NULL values.
 * @return A new array of matching rows (empty when nothing matches), or
 *         NULL on an invalid column name, an unknown family or genus, or a
 *         failed query.
 * @par Callers
 *      search.c: librefish_command_search(),
 *      search.c: librefish_command_search_all()
 */
cJSON *librefish_db_search(sqlite3 *db, const char *keywords,
                           const char *search_field, const char *display_fields,
                           bool disable_glob, bool skip_null);

/*
 * ====================================================== Writing fish data
 */

/**
 * @brief Inserts a fish row, setting date_added and date_updated.
 * @param db          An open connection.
 * @param fields      The columns and values (at least one).
 * @param field_count The number of entries in @p fields.
 * @return true on success (the new id is sqlite3_last_insert_rowid());
 *         false on failure (SQLite keeps the reason, e.g. a CHECK rule).
 * @par Callers
 *      input.c: librefish_input_add_fish_json()
 */
bool librefish_db_add_fish(sqlite3 *db, resolved_field_t *fields,
                           int field_count);

/**
 * @brief Changes columns of a fish and sets date_updated.
 * @param db           An open connection.
 * @param fields       The columns and new values.
 * @param field_count  The number of entries in @p fields.
 * @param null_columns Columns to set to NULL (a field given as null).
 * @param null_count   The number of entries in @p null_columns.
 * @param fish_id      The fish.
 * @return true on success, false on failure (SQLite keeps the reason).
 * @par Callers
 *      input.c: librefish_input_update_fish_json()
 */
bool librefish_db_update_fish(sqlite3 *db, resolved_field_t *fields,
                              int field_count, char null_columns[][128],
                              int null_count, int fish_id);

/**
 * @brief Deletes a fish. Its geo areas, images and links go with it
 *        (ON DELETE CASCADE); the shared entries it used stay.
 * @param db      An open connection.
 * @param fish_id The fish.
 * @return true on success (also when no such fish exists); false on failure.
 * @par Callers
 *      delete.c: librefish_command_delete()
 */
bool librefish_db_delete_fish(sqlite3 *db, int fish_id);

/**
 * @brief Deletes every geo area of a fish, before a new list replaces them.
 * @param db      An open connection.
 * @param fish_id The fish.
 * @return true on success, false on failure (SQLite keeps the reason).
 * @par Callers
 *      input.c: write_relations()
 */
bool librefish_db_clear_fish_geo_areas(sqlite3 *db, int fish_id);

/**
 * @brief Adds a geo area to a fish (an empty label or country is stored as
 *        NULL).
 * @param db      An open connection.
 * @param fish_id The fish the area belongs to.
 * @param geo     The area.
 * @return true on success; false on failure (SQLite keeps the reason, e.g.
 *         a latitude out of range).
 * @par Callers
 *      input.c: write_relations()
 */
bool librefish_db_add_geo_area(sqlite3 *db, int fish_id, const geo_area_t *geo);

/*
 * ====================================================== Look-alike links
 */

/**
 * @brief The scientific names of the look-alike species a fish declared
 *        (its own rows only, one direction), in name order.
 * @param db      An open connection.
 * @param fish_id The fish.
 * @return A new array of strings (empty when it has none), or NULL on
 *         failure.
 * @par Callers
 *      db.c: add_relationships_to_json()
 */
cJSON *librefish_db_similar_names(sqlite3 *db, int fish_id);

/**
 * @brief Removes the look-alike links a fish declared (its own rows);
 *        links other fish declared to it stay.
 * @param db      An open connection.
 * @param fish_id The fish.
 * @return true on success, false on failure.
 * @par Callers
 *      input.c: librefish_input_write_similar()
 */
bool librefish_db_similar_clear(sqlite3 *db, int fish_id);

/**
 * @brief Links two fish as look-alikes: one row, owned by fish_id (the
 *        fish that named the other); an existing link is kept. Only
 *        fish_id shows the link: librefish_db_similar_names() reads a
 *        fish's own rows, never the ones other fish declared to it.
 * @param db         An open connection.
 * @param fish_id    One fish.
 * @param similar_id The other (must differ: a CHECK rule).
 * @return true on success, false on failure.
 * @par Callers
 *      input.c: librefish_input_write_similar()
 */
bool librefish_db_similar_add(sqlite3 *db, int fish_id, int similar_id);

/*
 * ============================================ Database check (db_check.c)
 */

/**
 * @brief Checks the database (db_check.c): SQLite's integrity check,
 *        foreign key links, and notes that are not errors (unused shared
 *        entries, entries that are only a name, fish without a family or
 *        genus).
 * @param db An open connection.
 * @return A new object {"integrity_problems", "broken_links", "unused",
 *         "only_a_name", "fish_without_family", "fish_without_genus"}, or
 *         NULL when a query fails.
 * @par Callers
 *      check.c: librefish_command_check()
 */
cJSON *librefish_db_check(sqlite3 *db);

/*
 * ============================================ Shared tables (db_entity.c)
 *
 *
 * Every shared table has the same shape: an id, a unique name, and its own
 * fields. One description per table (librefish_entity_t) lets one set of
 * functions read, write and link all of them, so adding a field to a
 * shared table is one line in db_entity.c plus its schema column.
 */

/**
 * @brief The number of shared tables, for looping over them in order.
 * @return The number of rows of ENTITIES[].
 * @par Callers
 *      15 functions in 8 files: check.c, common.c, db.c, db_check.c,
 *      import.c, input.c, list.c, search.c
 */
int librefish_db_entity_count(void);

/**
 * @brief The shared table at a position.
 * @param index 0 to librefish_db_entity_count() - 1.
 * @return The table, or NULL when @p index is out of range.
 * @par Callers
 *      15 functions in 8 files: check.c, common.c, db.c, db_check.c,
 *      import.c, input.c, list.c, search.c
 */
const librefish_entity_t *librefish_db_entity_at(int index);

/**
 * @brief Finds a shared table by its noun or plural ("lure", "lures").
 * @param word The word the user typed.
 * @return The table, or NULL when the word names none (including "fish").
 * @par Callers
 *      db.c: librefish_db_search(), list.c: parse_where(), main.c: main()
 */
const librefish_entity_t *librefish_db_entity_find(const char *word);

/**
 * @brief The type of one field of a shared table.
 * @param e     The table.
 * @param field The field name.
 * @return Its type, or FIELD_TYPE_UNKNOWN when it is not one of the table's
 *         fields ("id" and "name" included).
 * @par Callers
 *      common.c: librefish_common_check_entity_fields(),
 *      input.c: add_entity_item()
 */
field_type_t librefish_db_entity_field_type(const librefish_entity_t *e,
                                            const char *field);

/**
 * @brief An empty entry to fill in: name, every field, and the image
 *        fields when the table has images, all null. Needs no database.
 * @param e The table.
 * @return A new object, or NULL when out of memory.
 * @par Callers
 *      add.c: librefish_command_add(), import.c: overwrite(),
 *      template.c: librefish_command_template()
 */
cJSON *librefish_db_entity_template(const librefish_entity_t *e);

/**
 * @brief Finds an entry by id (all digits) or by name (exact).
 * @param db    An open connection.
 * @param e     The table.
 * @param ident "3", or "texas rig".
 * @return Its id, or -1 when there is none or the query fails (tell them
 *         apart with librefish_common_db_status()).
 * @par Callers
 *      common.c: add_linked_entries(),
 *      common.c: librefish_common_resolve_target(),
 *      db.c: librefish_db_search(), import.c: look_up()
 */
int librefish_db_entity_find_id(sqlite3 *db, const librefish_entity_t *e,
                                const char *ident);

/**
 * @brief Finds an entry by name, creating it with only its name when it
 *        does not exist yet (a fish naming a new lure).
 * @param db   An open connection.
 * @param e    The table.
 * @param name The entry's name (checked by the caller).
 * @return Its id, or -1 on failure.
 * @par Callers
 *      input.c: resolve_lookup(), input.c: write_relations()
 */
int librefish_db_entity_get_or_create(sqlite3 *db, const librefish_entity_t *e,
                                      const char *name);

/**
 * @brief Copies an entry's name into a buffer.
 * @param db       An open connection.
 * @param e        The table.
 * @param id       The entry.
 * @param out      Receives the name (cut to fit).
 * @param out_size The size of @p out.
 * @return true when the entry exists.
 * @par Callers
 *      db.c: substitute_names()
 */
bool librefish_db_entity_name(sqlite3 *db, const librefish_entity_t *e, int id,
                              char *out, size_t out_size);

/**
 * @brief Builds one entry's JSON: its name, fields and images (not the fish
 *        that use it: see librefish_db_entity_fish()).
 * @param db            An open connection.
 * @param e             The table.
 * @param id            The entry.
 * @param skip_null     true to leave out NULL values.
 * @param include_image true to include image data (base64).
 * @return A new object, or NULL when the entry does not exist or the query
 *         fails.
 * @par Callers
 *      common.c: add_bundle_entry(), delete.c: librefish_command_delete(),
 *      export.c: librefish_command_export(), import.c: classify(),
 *      modify.c: librefish_command_modify(),
 *      view.c: librefish_command_view()
 */
cJSON *librefish_db_entity_get(sqlite3 *db, const librefish_entity_t *e, int id,
                               bool skip_null, bool include_image);

/**
 * @brief Lists every entry of a table (id, name, fields), in name order.
 * @param db        An open connection.
 * @param e         The table.
 * @param skip_null true to leave out NULL values.
 * @return A new array, or NULL when the query fails.
 * @par Callers
 *      common.c: librefish_common_build_bundle(),
 *      list.c: librefish_command_list(),
 *      list.c: librefish_command_list_all()
 */
cJSON *librefish_db_entity_list(sqlite3 *db, const librefish_entity_t *e,
                                bool skip_null);

/**
 * @brief The scientific names of the fish that use an entry.
 * @param db An open connection.
 * @param e  The table.
 * @param id The entry.
 * @return A new array of strings, or NULL when the query fails.
 * @par Callers
 *      delete.c: librefish_command_delete(),
 *      view.c: librefish_command_view()
 */
cJSON *librefish_db_entity_fish(sqlite3 *db, const librefish_entity_t *e,
                                int id);

/**
 * @brief Finds the entries whose name or description matches a pattern.
 * @param db           An open connection.
 * @param e            The table.
 * @param pattern      A GLOB pattern ("*rig*", case sensitive), or with
 *                     @p disable_glob plain text found anywhere, in any
 *                     case.
 * @param disable_glob true for plain-text matching (-G).
 * @return A new array of rows (id, name, fields), or NULL when the query
 *         fails.
 * @par Callers
 *      search.c: librefish_command_search(),
 *      search.c: librefish_command_search_all()
 */
cJSON *librefish_db_entity_search(sqlite3 *db, const librefish_entity_t *e,
                                  const char *pattern, bool disable_glob);

/**
 * @brief Deletes an entry. Its links to fish and its images go with it;
 *        the fish themselves stay (a fish's family or genus becomes NULL).
 * @param db An open connection.
 * @param e  The table.
 * @param id The entry.
 * @return true on success, false on failure.
 * @par Callers
 *      delete.c: librefish_command_delete()
 */
bool librefish_db_entity_delete(sqlite3 *db, const librefish_entity_t *e,
                                int id);

/**
 * @brief Removes every link of a fish to one linked table (baits, lures or
 *        rods), before a new list replaces them.
 * @param db      An open connection.
 * @param e       The linked table (e->link_table is not NULL).
 * @param fish_id The fish.
 * @return true on success, false on failure.
 * @par Callers
 *      input.c: write_relations()
 */
bool librefish_db_link_clear(sqlite3 *db, const librefish_entity_t *e,
                             int fish_id);

/**
 * @brief Links a fish to an entry of a linked table; an existing link is
 *        kept.
 * @param db       An open connection.
 * @param e        The linked table.
 * @param fish_id  The fish.
 * @param entry_id The entry.
 * @return true on success, false on failure.
 * @par Callers
 *      input.c: write_relations()
 */
bool librefish_db_link_add(sqlite3 *db, const librefish_entity_t *e,
                           int fish_id, int entry_id);

/**
 * @brief The names of the entries a fish is linked to, in the order they
 *        were linked (the order of the list the fish was last given).
 * @param db      An open connection.
 * @param e       The linked table.
 * @param fish_id The fish.
 * @return A new array of strings, or NULL when the query fails.
 * @par Callers
 *      db.c: add_relationships_to_json()
 */
cJSON *librefish_db_link_names(sqlite3 *db, const librefish_entity_t *e,
                               int fish_id);

/*
 * =================================================== Images (db_images.c)
 *
 *
 * Every function takes the owner as its column in the images table
 * ("fish_id", "lure_id", "bait_id", "rod_id") and the owner's id. The
 * column is checked against that list before it is put into any SQL.
 */

/**
 * @brief Adds an owner's images to its JSON: "thumbnail" and
 *        "primary_photo" as objects, "photos" as a list.
 * @param db            An open connection.
 * @param root          The owner's JSON object.
 * @param owner_column  "fish_id", "lure_id", "bait_id" or "rod_id"; any
 *                      other value adds nothing.
 * @param owner_id      The owner's id.
 * @param skip_null     true to leave out the image fields that are empty.
 * @param include_image true to include the data (base64); otherwise each
 *                      image carries filename and mime only.
 * @par Callers
 *      db.c: librefish_db_get_fish(), db.c: librefish_db_list(),
 *      db_entity.c: librefish_db_entity_get()
 */
void librefish_db_images_to_json(sqlite3 *db, cJSON *root,
                                 const char *owner_column, int owner_id,
                                 bool skip_null, bool include_image);

/**
 * @brief Stores the thumbnail or primary photo of an owner, replacing the
 *        one it had.
 * @param db           An open connection.
 * @param owner_column The owner's column in images (see
 *                     librefish_db_images_to_json()).
 * @param owner_id     The owner's id.
 * @param role         "thumbnail" or "primary_photo".
 * @param blob         The image bytes (type already verified).
 * @param blob_size    The number of bytes.
 * @param filename     The file name to keep with it.
 * @param mime         Its type, e.g. "image/png".
 * @return true on success, false on failure or an invalid owner column.
 * @par Callers
 *      images.c: write_single()
 */
bool librefish_db_image_set(sqlite3 *db, const char *owner_column, int owner_id,
                            const char *role, const unsigned char *blob,
                            size_t blob_size, const char *filename,
                            const char *mime);

/**
 * @brief Changes the file name and/or type of a stored thumbnail or primary
 *        photo, keeping its data.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param role         "thumbnail" or "primary_photo".
 * @param filename     The new file name, or NULL to keep it.
 * @param mime         The new type, or NULL to keep it.
 * @return 1 when it was changed, 0 when the owner has no such image, -1 on
 *         failure.
 * @par Callers
 *      images.c: write_single()
 */
int librefish_db_image_rename(sqlite3 *db, const char *owner_column,
                              int owner_id, const char *role,
                              const char *filename, const char *mime);

/**
 * @brief Removes the thumbnail or primary photo of an owner.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param role         "thumbnail" or "primary_photo".
 * @return true on success (also when there was none), false on failure.
 * @par Callers
 *      db_images.c: librefish_db_image_set(), images.c: write_single()
 */
bool librefish_db_image_clear(sqlite3 *db, const char *owner_column,
                              int owner_id, const char *role);

/**
 * @brief The highest id of an owner's extra photos, so a new list can be
 *        added after them and the old ones deleted afterwards.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @return The highest id, 0 when it has none, -1 on failure.
 * @par Callers
 *      images.c: write_photos()
 */
int librefish_db_photos_max_id(sqlite3 *db, const char *owner_column,
                               int owner_id);

/**
 * @brief Adds an extra photo at the end of an owner's photo list.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param blob         The image bytes (type already verified).
 * @param blob_size    The number of bytes.
 * @param filename     The file name to keep with it.
 * @param mime         Its type.
 * @param caption      Its caption, or NULL for none.
 * @return true on success, false on failure.
 * @par Callers
 *      images.c: write_photos()
 */
bool librefish_db_add_photo(sqlite3 *db, const char *owner_column, int owner_id,
                            const unsigned char *blob, size_t blob_size,
                            const char *filename, const char *mime,
                            const char *caption);

/**
 * @brief Copies one of the owner's stored photos to the end of its list
 *        (keeping a photo in a new order), optionally with new data, name,
 *        type or caption.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param photo_id     The photo to copy; must be one of the owner's.
 * @param blob         New image bytes, or NULL to keep the stored ones.
 * @param blob_size    The number of bytes in @p blob.
 * @param filename     A new file name, or NULL to keep it.
 * @param mime         A new type, or NULL to keep it.
 * @param set_caption  true to replace the caption with @p caption.
 * @param caption      The new caption (NULL clears it) when @p set_caption.
 * @param found        Set to false when @p photo_id is not the owner's.
 * @return true on success (check @p found), false on failure.
 * @par Callers
 *      images.c: write_photos()
 */
bool librefish_db_copy_photo(sqlite3 *db, const char *owner_column,
                             int owner_id, int photo_id,
                             const unsigned char *blob, size_t blob_size,
                             const char *filename, const char *mime,
                             bool set_caption, const char *caption,
                             bool *found);

/**
 * @brief Deletes the owner's extra photos with an id up to @p up_to_id: the
 *        old list, after the new one was added after it.
 * @param db           An open connection.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param up_to_id     The highest id to delete (from
 *                     librefish_db_photos_max_id()).
 * @return true on success, false on failure.
 * @par Callers
 *      images.c: write_photos()
 */
bool librefish_db_delete_photos(sqlite3 *db, const char *owner_column,
                                int owner_id, int up_to_id);

#endif
