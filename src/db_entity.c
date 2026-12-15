/**
 * @file db_entity.c
 * @brief The shared tables (families, genera, baits, lures, rods): one
 *        description of each table and one set of functions for all of
 *        them. See the "Shared tables" section of db.h.
 *
 * Table and column names are put into the SQL text with snprintf(), since
 * SQLite cannot bind a name with '?'. They only ever come from the
 * constant tables below, never from the user; every value is still bound.
 * The core arrays are static and are private to this file, other files
 * reach it only through librefish_db_entity_count() and
 * librefish_db_entity_at(i). Instead of creating functions for each
 * separate action (e.g. 'add_fish', 'add_genus', 'add_family', 'add_bait')
 * this section handles iterating over entities generally instead.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

#include "db.h"
#include "style.h"

/* ---- The tables ---- */

/** @brief The fields of the family table (each table: column order, without id
 * and name). */
static const librefish_entity_field_t FAMILY_FIELDS[] = {
    {"description", FIELD_TYPE_TEXT},
};

/** @brief The fields of the genus table. */
static const librefish_entity_field_t GENUS_FIELDS[] = {
    {"description", FIELD_TYPE_TEXT},
};

/** @brief The fields of the bait table. */
static const librefish_entity_field_t BAIT_FIELDS[] = {
    {"bait_type", FIELD_TYPE_TEXT},
    {"description", FIELD_TYPE_TEXT},
};

/** @brief The fields of the lure table. */
static const librefish_entity_field_t LURE_FIELDS[] = {
    {"lure_type", FIELD_TYPE_TEXT},
    {"weight_min", FIELD_TYPE_REAL},
    {"weight_max", FIELD_TYPE_REAL},
    {"running_depth_min", FIELD_TYPE_REAL},
    {"running_depth_max", FIELD_TYPE_REAL},
    {"description", FIELD_TYPE_TEXT},
};

/** @brief The fields of the rod table. */
static const librefish_entity_field_t ROD_FIELDS[] = {
    {"reel_type", FIELD_TYPE_TEXT},
    {"technique", FIELD_TYPE_TEXT},
    {"rod_length_min", FIELD_TYPE_REAL},
    {"rod_length_max", FIELD_TYPE_REAL},
    {"lure_weight_min", FIELD_TYPE_REAL},
    {"lure_weight_max", FIELD_TYPE_REAL},
    {"line_type", FIELD_TYPE_TEXT},
    {"line_test_min", FIELD_TYPE_REAL},
    {"line_test_max", FIELD_TYPE_REAL},
    {"fly_line_weight_min", FIELD_TYPE_INTEGER},
    {"fly_line_weight_max", FIELD_TYPE_INTEGER},
    {"leader_type", FIELD_TYPE_TEXT},
    {"leader_test", FIELD_TYPE_REAL},
    {"hook_type", FIELD_TYPE_TEXT},
    {"hook_size_min", FIELD_TYPE_TEXT},
    {"hook_size_max", FIELD_TYPE_TEXT},
    {"description", FIELD_TYPE_TEXT},
};

/** @brief The number of elements of an array (not of a pointer). */
#define COUNT_OF(array) ((int)(sizeof(array) / sizeof(array[0])))

/**
 * @brief The shared tables, in the order a bundle holds them: everything a
 *        fish can link to comes before the fish themselves. The columns
 *        follow librefish_entity_t: noun, plural, table, fish JSON key,
 *        link table (NULL when the fish row holds the id), link column,
 *        image owner column (NULL: no images), fields, field count.
 */
static const librefish_entity_t ENTITIES[] = {
    {"family", "families", "families", "family", NULL, "family_id", NULL,
     FAMILY_FIELDS, COUNT_OF(FAMILY_FIELDS)},
    {"genus", "genera", "genera", "genus", NULL, "genus_id", NULL, GENUS_FIELDS,
     COUNT_OF(GENUS_FIELDS)},
    {"bait", "baits", "baits", "baits", "fish_baits", "bait_id", "bait_id",
     BAIT_FIELDS, COUNT_OF(BAIT_FIELDS)},
    {"lure", "lures", "lures", "lures", "fish_lures", "lure_id", "lure_id",
     LURE_FIELDS, COUNT_OF(LURE_FIELDS)},
    {"rod", "rods", "rods", "rods", "fish_rods", "rod_id", "rod_id", ROD_FIELDS,
     COUNT_OF(ROD_FIELDS)},
};

int librefish_db_entity_count(void)
{
    return COUNT_OF(ENTITIES);
}

const librefish_entity_t *librefish_db_entity_at(int index)
{
    if (index < 0 || index >= COUNT_OF(ENTITIES)) return NULL;
    return &ENTITIES[index];
}

const librefish_entity_t *librefish_db_entity_find(const char *word)
{
    if (word == NULL) return NULL;

    for (int i = 0; i < COUNT_OF(ENTITIES); i++) {
        if (strcmp(word, ENTITIES[i].noun) == 0 ||
            strcmp(word, ENTITIES[i].plural) == 0) {
            return &ENTITIES[i];
        }
    }

    return NULL;
}

field_type_t librefish_db_entity_field_type(const librefish_entity_t *e,
                                            const char *field)
{
    for (int i = 0; i < e->field_count; i++) {
        if (strcmp(e->fields[i].name, field) == 0) return e->fields[i].type;
    }

    return FIELD_TYPE_UNKNOWN;
}

cJSON *librefish_db_entity_template(const librefish_entity_t *e)
{
    cJSON *root = cJSON_CreateObject();
    if (root == NULL) return NULL;

    cJSON_AddNullToObject(root, "name");
    for (int i = 0; i < e->field_count; i++) {
        cJSON_AddNullToObject(root, e->fields[i].name);
    }

    if (e->image_column != NULL) {
        cJSON_AddNullToObject(root, "thumbnail");
        cJSON_AddNullToObject(root, "primary_photo");
        cJSON_AddNullToObject(root, "photos");
    }

    return root;
}

/* ---- Helpers ---- */

/**
 * @brief Builds SQL text from a printf format and prepares it.
 *
 * Only for table and column names from the constant tables above (SQLite
 * cannot bind a name); values are bound by the caller with '?'.
 *
 * @param db  An open connection.
 * @param fmt A printf format, then its arguments. The text must fit in 512
 *            bytes.
 * @return A prepared statement the caller finalizes, or NULL (too long, or
 *         the prepare failed).
 * @par Callers
 *      11 functions in 1 files: db_entity.c
 */
static sqlite3_stmt *prepare(sqlite3 *db, const char *fmt, ...)
    SANITTY_PRINTF_FMT(2, 3);

static sqlite3_stmt *prepare(sqlite3 *db, const char *fmt, ...)
{
    char sql[512];
    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(sql, sizeof(sql), fmt, args);
    va_end(args);

    if (n < 0 || (size_t)n >= sizeof(sql)) {
        printty_debug("SQL statement too long for its buffer\n");
        return NULL;
    }

    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    return stmt;
}

/**
 * @brief Steps a statement that returns no rows, then finalizes it.
 * @param db   The connection, for the debug message.
 * @param stmt A prepared statement, or NULL (a failed prepare()).
 * @return true when it ran to completion.
 * @par Callers
 *      db_entity.c: librefish_db_entity_delete(),
 *      db_entity.c: librefish_db_entity_get_or_create(),
 *      db_entity.c: librefish_db_link_add(),
 *      db_entity.c: librefish_db_link_clear(),
 *      dispatch.c: librefish_command_table(), import.c: run_items()
 */
static bool run(sqlite3 *db, sqlite3_stmt *stmt)
{
    if (stmt == NULL) return false;

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) printty_debug("statement failed: %s\n", sqlite3_errmsg(db));

    sqlite3_finalize(stmt);
    return ok;
}

/**
 * @brief Collects the first column of every row as a string, then
 *        finalizes the statement.
 * @param stmt A prepared statement, or NULL.
 * @return A new array of strings, or NULL when @p stmt is NULL or out of
 *         memory.
 * @par Callers
 *      db_entity.c: librefish_db_entity_fish(),
 *      db_entity.c: librefish_db_link_names()
 */
static cJSON *collect_names(sqlite3_stmt *stmt)
{
    if (stmt == NULL) return NULL;

    cJSON *names = cJSON_CreateArray();
    while (names != NULL && sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON_AddItemToArray(
            names,
            cJSON_CreateString((const char *)sqlite3_column_text(stmt, 0)));
    }

    sqlite3_finalize(stmt);
    return names;
}

/**
 * @brief Tells whether a target is an id: all digits (a name cannot be,
 *        by a CHECK rule).
 * @param text The target the user typed.
 * @return true for one or more digits and nothing else.
 * @par Callers
 *      db_entity.c: librefish_db_entity_find_id()
 */
static bool is_id(const char *text)
{
    if (text[0] == '\0') return false;

    for (size_t i = 0; text[i] != '\0'; i++) {
        if (text[i] < '0' || text[i] > '9') return false;
    }

    return true;
}

/* ---- Finding, reading and deleting entries ---- */

int librefish_db_entity_find_id(sqlite3 *db, const librefish_entity_t *e,
                                const char *ident)
{
    if (db == NULL || e == NULL || ident == NULL) return -1;

    bool by_id = is_id(ident);
    sqlite3_stmt *stmt = prepare(db, "SELECT id FROM %s WHERE %s = ?;",
                                 e->table, by_id ? "id" : "name");
    if (stmt == NULL) return -1;

    if (by_id) {
        sqlite3_bind_int64(stmt, 1, strtoll(ident, NULL, 10));
    } else {
        sqlite3_bind_text(stmt, 1, ident, -1, SQLITE_TRANSIENT);
    }

    int id = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) id = sqlite3_column_int(stmt, 0);

    sqlite3_finalize(stmt);
    return id;
}

int librefish_db_entity_get_or_create(sqlite3 *db, const librefish_entity_t *e,
                                      const char *name)
{
    /* Look up by name only, a name that is all digits is refused by the
     * schema when it is created below */
    sqlite3_stmt *stmt =
        prepare(db, "SELECT id FROM %s WHERE name = ?;", e->table);
    if (stmt == NULL) return -1;

    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT);

    int id = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) id = sqlite3_column_int(stmt, 0);
    sqlite3_finalize(stmt);

    if (id > 0) return id;

    stmt = prepare(db, "INSERT INTO %s (name) VALUES (?);", e->table);
    if (stmt == NULL) return -1;

    sqlite3_bind_text(stmt, 1, name, -1, SQLITE_TRANSIENT);
    if (!run(db, stmt)) return -1;

    return (int)sqlite3_last_insert_rowid(db);
}

bool librefish_db_entity_name(sqlite3 *db, const librefish_entity_t *e, int id,
                              char *out, size_t out_size)
{
    sqlite3_stmt *stmt =
        prepare(db, "SELECT name FROM %s WHERE id = ?;", e->table);
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, id);

    bool found = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        snprintf(out, out_size, "%s",
                 (const char *)sqlite3_column_text(stmt, 0));
        found = true;
    }

    sqlite3_finalize(stmt);
    return found;
}

cJSON *librefish_db_entity_get(sqlite3 *db, const librefish_entity_t *e, int id,
                               bool skip_null, bool include_image)
{
    if (db == NULL || e == NULL || id < 0) return NULL;

    sqlite3_stmt *stmt =
        prepare(db, "SELECT * FROM %s WHERE id = ?;", e->table);
    if (stmt == NULL) return NULL;

    sqlite3_bind_int64(stmt, 1, id);

    if (sqlite3_step(stmt) != SQLITE_ROW) {
        sqlite3_finalize(stmt);
        return NULL;
    }

    cJSON *root = cJSON_CreateObject();
    if (root != NULL) librefish_db_row_to_json(stmt, root, skip_null);
    sqlite3_finalize(stmt);
    if (root == NULL) return NULL;

    /* An id only means something inside one database file */
    cJSON_DeleteItemFromObject(root, "id");

    if (e->image_column != NULL) {
        librefish_db_images_to_json(db, root, e->image_column, id, skip_null,
                                    include_image);
    }

    return root;
}

cJSON *librefish_db_entity_list(sqlite3 *db, const librefish_entity_t *e,
                                bool skip_null)
{
    sqlite3_stmt *stmt =
        prepare(db, "SELECT * FROM %s ORDER BY name;", e->table);
    if (stmt == NULL) return NULL;

    cJSON *rows = cJSON_CreateArray();
    while (rows != NULL && sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON *row = cJSON_CreateObject();
        librefish_db_row_to_json(stmt, row, skip_null);
        cJSON_AddItemToArray(rows, row);
    }

    sqlite3_finalize(stmt);
    return rows;
}

cJSON *librefish_db_entity_fish(sqlite3 *db, const librefish_entity_t *e,
                                int id)
{
    sqlite3_stmt *stmt = NULL;

    if (e->link_table != NULL) {
        stmt = prepare(
            db,
            "SELECT f.scientific_name FROM fish f JOIN %s l ON "
            "l.fish_id = f.id WHERE l.%s = ? ORDER BY f.scientific_name;",
            e->link_table, e->link_column);
    } else {
        stmt = prepare(db,
                       "SELECT scientific_name FROM fish WHERE %s = ? "
                       "ORDER BY scientific_name;",
                       e->link_column);
    }

    if (stmt == NULL) return NULL;
    sqlite3_bind_int64(stmt, 1, id);
    return collect_names(stmt);
}

cJSON *librefish_db_entity_search(sqlite3 *db, const librefish_entity_t *e,
                                  const char *pattern, bool disable_glob)
{
    /* GLOB takes the user's * and ? as typed (and is case-sensitive);
     * LIKE with % around the text finds it anywhere, in any case */
    const char *op = disable_glob ? "LIKE" : "GLOB";
    sqlite3_stmt *stmt = prepare(
        db,
        "SELECT * FROM %s WHERE name %s ?1 OR description %s ?1 ORDER BY name;",
        e->table, op, op);
    if (stmt == NULL) return NULL;

    char like[1024];
    snprintf(like, sizeof(like), "%%%s%%", pattern);
    sqlite3_bind_text(stmt, 1, disable_glob ? like : pattern, -1,
                      SQLITE_TRANSIENT);

    cJSON *rows = cJSON_CreateArray();
    while (rows != NULL && sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON *row = cJSON_CreateObject();
        librefish_db_row_to_json(stmt, row, true);
        cJSON_AddItemToArray(rows, row);
    }

    sqlite3_finalize(stmt);
    return rows;
}

bool librefish_db_entity_delete(sqlite3 *db, const librefish_entity_t *e,
                                int id)
{
    /* Links and images cascade; a fish's family_id or genus_id is set to
     * NULL (ON DELETE SET NULL) */
    sqlite3_stmt *stmt = prepare(db, "DELETE FROM %s WHERE id = ?;", e->table);
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, id);
    return run(db, stmt);
}

/* ---- Links between fish and baits, lures and rods ---- */

bool librefish_db_link_clear(sqlite3 *db, const librefish_entity_t *e,
                             int fish_id)
{
    if (e->link_table == NULL) return false;

    sqlite3_stmt *stmt =
        prepare(db, "DELETE FROM %s WHERE fish_id = ?;", e->link_table);
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, fish_id);
    return run(db, stmt);
}

bool librefish_db_link_add(sqlite3 *db, const librefish_entity_t *e,
                           int fish_id, int entry_id)
{
    if (e->link_table == NULL) return false;

    /* Use OR IGNORE for the same name listed twice becomes linked once */
    sqlite3_stmt *stmt =
        prepare(db, "INSERT OR IGNORE INTO %s (fish_id, %s) VALUES (?, ?);",
                e->link_table, e->link_column);
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, fish_id);
    sqlite3_bind_int64(stmt, 2, entry_id);
    return run(db, stmt);
}

cJSON *librefish_db_link_names(sqlite3 *db, const librefish_entity_t *e,
                               int fish_id)
{
    if (e->link_table == NULL) return NULL;

    /* A link row's rowid grows as links are added, so ordering by it keeps
     * the order the list was given in */
    sqlite3_stmt *stmt =
        prepare(db,
                "SELECT e.name FROM %s e JOIN %s l ON l.%s = e.id "
                "WHERE l.fish_id = ? ORDER BY l.rowid;",
                e->table, e->link_table, e->link_column);
    if (stmt == NULL) return NULL;

    sqlite3_bind_int64(stmt, 1, fish_id);
    return collect_names(stmt);
}
