/**
 * @file db_check.c
 * @brief 'librefish check': is the database file sound, and is anything in
 *        it worth a look. Two kinds of results:
 *          - problems: SQLite's own integrity check, and links that point
 *            at rows that do not exist (foreign keys). These mean damage.
 *          - notes: entries no fish uses, entries that are only a name
 *            (made by a fish naming them), fish without a family or genus.
 *            The database is fine; these are things to fill in or tidy.
 */

#include <stdio.h>
#include <string.h>

#include "db.h"
#include "style.h"

/**
 * @brief Runs a query and collects every row as an object (column name ->
 *        value, NULL columns left out).
 * @param db  An open connection.
 * @param sql The query (constant text).
 * @return A new array of row objects, or NULL when the query fails.
 * @par Callers
 *      db_check.c: librefish_db_check()
 */
static cJSON *collect(sqlite3 *db, const char *sql)
{
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    cJSON *rows = cJSON_CreateArray();
    int rc = SQLITE_ROW;
    while (rows != NULL && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        cJSON *row = cJSON_CreateObject();
        librefish_db_row_to_json(stmt, row, true);
        cJSON_AddItemToArray(rows, row);
    }

    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        cJSON_Delete(rows);
        return NULL;
    }

    return rows;
}

/**
 * @brief Adds a list to the report under @p key; a NULL list (a failed
 *        query) fails the whole check.
 * @param report The report object.
 * @param key    The member name.
 * @param rows   The list, or NULL.
 * @return false when @p rows is NULL.
 * @par Callers
 *      db_check.c: librefish_db_check()
 */
static bool add_list(cJSON *report, const char *key, cJSON *rows)
{
    if (rows == NULL) return false;
    cJSON_AddItemToObject(report, key, rows);
    return true;
}

cJSON *librefish_db_check(sqlite3 *db)
{
    cJSON *report = cJSON_CreateObject();
    if (report == NULL) return NULL;

    /* SQLite answers one row "ok" when the file is sound, otherwise one
     * row per problem */
    cJSON *integrity = collect(db, "PRAGMA integrity_check;");
    if (integrity == NULL) goto fail;

    const cJSON *first = cJSON_GetArrayItem(integrity, 0);
    const cJSON *text =
        cJSON_GetObjectItemCaseSensitive(first, "integrity_check");

    if (cJSON_GetArraySize(integrity) == 1 && cJSON_IsString(text) &&
        strcmp(text->valuestring, "ok") == 0) {
        cJSON_Delete(integrity);
        integrity = cJSON_CreateArray();
    }

    if (!add_list(report, "integrity_problems", integrity)) {
        goto fail;
    }

    /* One row per link whose target is missing: table, rowid, parent */
    if (!add_list(report, "broken_links",
                  collect(db, "PRAGMA foreign_key_check;"))) {
        goto fail;
    }

    /* Notes, per shared table: entries no fish uses, and entries that are
     * only a name (every other field NULL, no image) */
    cJSON *unused = cJSON_AddObjectToObject(report, "unused");
    cJSON *bare = cJSON_AddObjectToObject(report, "only_a_name");
    if (unused == NULL || bare == NULL) goto fail;

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        char sql[1024];

        /* The names come from the program's own table (db_entity.c) */
        if (e->link_table != NULL) {
            snprintf(sql, sizeof(sql),
                     "SELECT id, name FROM %s WHERE id NOT IN "
                     "(SELECT %s FROM %s) ORDER BY name;",
                     e->table, e->link_column, e->link_table);
        } else {
            snprintf(
                sql, sizeof(sql),
                "SELECT id, name FROM %s WHERE id NOT IN "
                "(SELECT %s FROM fish WHERE %s IS NOT NULL) ORDER BY name;",
                e->table, e->link_column, e->link_column);
        }

        if (!add_list(unused, e->plural, collect(db, sql))) goto fail;

        /* "<every field> IS NULL AND ..." and, with images, no image row */
        char condition[768] = "";
        size_t used = 0;
        for (int f = 0; f < e->field_count; f++) {
            int n = snprintf(condition + used, sizeof(condition) - used,
                             "%s%s IS NULL", f > 0 ? " AND " : "",
                             e->fields[f].name);
            if (n < 0 || (size_t)n >= sizeof(condition) - used) goto fail;
            used += (size_t)n;
        }

        if (e->image_column != NULL) {
            int n = snprintf(
                condition + used, sizeof(condition) - used,
                " AND id NOT IN (SELECT %s FROM images WHERE %s IS NOT NULL)",
                e->image_column, e->image_column);
            if (n < 0 || (size_t)n >= sizeof(condition) - used) goto fail;
        }

        snprintf(sql, sizeof(sql),
                 "SELECT id, name FROM %s WHERE %s ORDER BY name;", e->table,
                 condition);

        if (!add_list(bare, e->plural, collect(db, sql))) goto fail;
    }

    if (!add_list(report, "fish_without_family",
                  collect(db, "SELECT id, scientific_name FROM fish WHERE "
                              "family_id IS NULL ORDER BY scientific_name;"))) {
        goto fail;
    }

    if (!add_list(report, "fish_without_genus",
                  collect(db, "SELECT id, scientific_name FROM fish WHERE "
                              "genus_id IS NULL ORDER BY scientific_name;"))) {
        goto fail;
    }

    return report;

fail:
    cJSON_Delete(report);
    return NULL;
}
