/**
 * @file db_images.c
 * @brief The images table: thumbnails, primary photos and extra photos of
 *        fish, lures, baits and rods. See the "Images" section of db.h.
 *
 * The owner is given as its column in the images table. Column names
 * cannot be bound with '?', so owner_is_valid() checks it against the four
 * real columns before it is put into any SQL text.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "db.h"
#include "style.h"
#include "../vendor/b64lite.h"

/**
 * @brief Checks an owner column against the four real ones before it is put
 *        into SQL text (a column name cannot be bound with '?').
 * @param owner_column "fish_id", "lure_id", "bait_id" or "rod_id".
 * @return true for one of those.
 * @par Callers
 *      db_images.c: librefish_db_copy_photo(), db_images.c: prepare_for()
 */
static bool owner_is_valid(const char *owner_column)
{
    static const char *const OWNERS[] = {"fish_id", "lure_id", "bait_id",
                                         "rod_id"};

    if (owner_column == NULL) return false;

    for (size_t i = 0; i < sizeof(OWNERS) / sizeof(OWNERS[0]); i++) {
        if (strcmp(owner_column, OWNERS[i]) == 0) return true;
    }

    printty_debug("not an image owner column: %s\n", owner_column);
    return false;
}

/**
 * @brief Builds "before + owner_column + after" and prepares it, after
 *        checking the owner column.
 * @param db           An open connection.
 * @param before       The SQL before the column name.
 * @param owner_column The owner column (checked by owner_is_valid()).
 * @param after        The SQL after it.
 * @return A prepared statement the caller finalizes, or NULL (invalid
 *         owner, text too long, or the prepare failed).
 * @par Callers
 *      db_images.c: librefish_db_add_photo(),
 *      db_images.c: librefish_db_delete_photos(),
 *      db_images.c: librefish_db_image_clear(),
 *      db_images.c: librefish_db_image_rename(),
 *      db_images.c: librefish_db_image_set(),
 *      db_images.c: librefish_db_images_to_json(),
 *      db_images.c: librefish_db_photos_max_id()
 */
static sqlite3_stmt *prepare_for(sqlite3 *db, const char *before,
                                 const char *owner_column, const char *after)
{
    if (!owner_is_valid(owner_column)) return NULL;

    char sql[512];
    int n = snprintf(sql, sizeof(sql), "%s%s%s", before, owner_column, after);
    if (n < 0 || (size_t)n >= sizeof(sql)) return NULL;

    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    return stmt;
}

/* Adds a BLOB column to an object as base64, a failed encode adds nothing */
/**
 * @brief Adds a BLOB column of the current row to an object as a base64
 *        string under "base64"; a failed encode adds nothing.
 * @param stmt   A statement positioned on a row.
 * @param column The BLOB column's index.
 * @param object The image object to add to.
 * @par Callers
 *      db_images.c: librefish_db_images_to_json()
 */
static void add_base64(sqlite3_stmt *stmt, int column, cJSON *object)
{
    const void *blob = sqlite3_column_blob(stmt, column);
    int blob_len = sqlite3_column_bytes(stmt, column);

    printty_debug("encoding data for column %i in base64 format...\n", column);

    size_t out_len = 0;
    char *encoded =
        b64lite_encode((const unsigned char *)blob, (size_t)blob_len, &out_len);
    if (encoded != NULL) {
        cJSON_AddStringToObject(object, "base64", encoded);
        free(encoded);
    }
}

void librefish_db_images_to_json(sqlite3 *db, cJSON *root,
                                 const char *owner_column, int owner_id,
                                 bool skip_null, bool include_image)
{
    /* Only read the bytes when they are going to be shown */
    sqlite3_stmt *stmt = prepare_for(
        db,
        include_image
            ? "SELECT role, id, filename, mime, caption, blob FROM images "
              "WHERE "
            : "SELECT role, id, filename, mime, caption FROM images WHERE ",
        owner_column, " = ? ORDER BY id;");
    if (stmt == NULL) return;

    sqlite3_bind_int64(stmt, 1, owner_id);

    cJSON *thumbnail = NULL;
    cJSON *primary_photo = NULL;
    cJSON *photos = cJSON_CreateArray();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *role = (const char *)sqlite3_column_text(stmt, 0);
        bool is_photo = strcmp(role, "photo") == 0;

        cJSON *image = cJSON_CreateObject();
        if (image == NULL) break;

        /* Only an extra photo shows its id: it is how a modify keeps it */
        if (is_photo)
            cJSON_AddNumberToObject(image, "id", sqlite3_column_int(stmt, 1));
        cJSON_AddStringToObject(image, "filename",
                                (const char *)sqlite3_column_text(stmt, 2));
        cJSON_AddStringToObject(image, "mime",
                                (const char *)sqlite3_column_text(stmt, 3));

        if (is_photo) {
            if (sqlite3_column_type(stmt, 4) == SQLITE_TEXT) {
                cJSON_AddStringToObject(
                    image, "caption",
                    (const char *)sqlite3_column_text(stmt, 4));
            } else if (!skip_null) {
                cJSON_AddNullToObject(image, "caption");
            }
        }

        if (include_image) add_base64(stmt, 5, image);

        if (is_photo) {
            cJSON_AddItemToArray(photos, image);
        } else if (strcmp(role, "thumbnail") == 0 && thumbnail == NULL) {
            thumbnail = image;
        } else if (strcmp(role, "primary_photo") == 0 &&
                   primary_photo == NULL) {
            primary_photo = image;
        } else {
            cJSON_Delete(image);
        }
    }

    sqlite3_finalize(stmt);

    /* Always in the same order - thumbnail, primary_photo, photos */
    if (thumbnail != NULL) {
        cJSON_AddItemToObject(root, "thumbnail", thumbnail);
    } else if (!skip_null) {
        cJSON_AddNullToObject(root, "thumbnail");
    }

    if (primary_photo != NULL) {
        cJSON_AddItemToObject(root, "primary_photo", primary_photo);
    } else if (!skip_null) {
        cJSON_AddNullToObject(root, "primary_photo");
    }

    if (cJSON_GetArraySize(photos) > 0) {
        cJSON_AddItemToObject(root, "photos", photos);
        return;
    }

    cJSON_Delete(photos);
    if (!skip_null) cJSON_AddNullToObject(root, "photos");
}

bool librefish_db_image_clear(sqlite3 *db, const char *owner_column,
                              int owner_id, const char *role)
{
    sqlite3_stmt *stmt = prepare_for(db, "DELETE FROM images WHERE ",
                                     owner_column, " = ? AND role = ?;");
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, owner_id);
    sqlite3_bind_text(stmt, 2, role, -1, SQLITE_STATIC);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) {
        printty_debug("failed to remove the %s: %s\n", role,
                      sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return ok;
}

bool librefish_db_image_set(sqlite3 *db, const char *owner_column, int owner_id,
                            const char *role, const unsigned char *blob,
                            size_t blob_size, const char *filename,
                            const char *mime)
{
    if (blob == NULL || filename == NULL || mime == NULL) return false;

    /* The unique index allows one thumbnail per owner, so the old one goes
     * first, the caller's transaction makes the two steps one change */
    if (!librefish_db_image_clear(db, owner_column, owner_id, role)) {
        return false;
    }

    sqlite3_stmt *stmt =
        prepare_for(db, "INSERT INTO images (", owner_column,
                    ", role, blob, filename, mime) VALUES (?, ?, ?, ?, ?);");
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, owner_id);
    sqlite3_bind_text(stmt, 2, role, -1, SQLITE_STATIC);
    sqlite3_bind_blob(stmt, 3, blob, (int)blob_size, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 4, filename, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 5, mime, -1, SQLITE_STATIC);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) {
        printty_debug("failed to store the %s: %s\n", role, sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return ok;
}

int librefish_db_image_rename(sqlite3 *db, const char *owner_column,
                              int owner_id, const char *role,
                              const char *filename, const char *mime)
{
    /* COALESCE picks the first non-NULL value, an unbound (NULL) parameter
     * keeps the stored one */
    sqlite3_stmt *stmt =
        prepare_for(db,
                    "UPDATE images SET filename = COALESCE(?1, filename), mime "
                    "= COALESCE(?2, mime) WHERE ",
                    owner_column, " = ?3 AND role = ?4;");
    if (stmt == NULL) return -1;

    if (filename != NULL) {
        sqlite3_bind_text(stmt, 1, filename, -1, SQLITE_STATIC);
    }

    if (mime != NULL) {
        sqlite3_bind_text(stmt, 2, mime, -1, SQLITE_STATIC);
    }

    sqlite3_bind_int64(stmt, 3, owner_id);
    sqlite3_bind_text(stmt, 4, role, -1, SQLITE_STATIC);

    int changed = -1;
    if (sqlite3_step(stmt) == SQLITE_DONE) {
        /* No row changed, there was no such image to rename */
        changed = sqlite3_changes(db) > 0 ? 1 : 0;
    } else {
        printty_debug("failed to rename the %s: %s\n", role,
                      sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return changed;
}

int librefish_db_photos_max_id(sqlite3 *db, const char *owner_column,
                               int owner_id)
{
    sqlite3_stmt *stmt =
        prepare_for(db, "SELECT COALESCE(MAX(id), 0) FROM images WHERE ",
                    owner_column, " = ? AND role = 'photo';");
    if (stmt == NULL) return -1;

    sqlite3_bind_int64(stmt, 1, owner_id);

    int max_id = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) max_id = sqlite3_column_int(stmt, 0);

    sqlite3_finalize(stmt);
    return max_id;
}

bool librefish_db_add_photo(sqlite3 *db, const char *owner_column, int owner_id,
                            const unsigned char *blob, size_t blob_size,
                            const char *filename, const char *mime,
                            const char *caption)
{
    if (blob == NULL || filename == NULL || mime == NULL) {
        printty_debug("invalid input parameter(s) for a new photo\n");
        return false;
    }

    sqlite3_stmt *stmt = prepare_for(db, "INSERT INTO images (", owner_column,
                                     ", role, blob, filename, mime, caption) "
                                     "VALUES (?, 'photo', ?, ?, ?, ?);");
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, owner_id);
    sqlite3_bind_blob(stmt, 2, blob, (int)blob_size, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 3, filename, -1, SQLITE_STATIC);
    sqlite3_bind_text(stmt, 4, mime, -1, SQLITE_STATIC);
    if (caption != NULL) {
        sqlite3_bind_text(stmt, 5, caption, -1, SQLITE_STATIC);
    } else {
        sqlite3_bind_null(stmt, 5);
    }

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) {
        printty_debug("failed to add photo: %s\n", sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return ok;
}

bool librefish_db_copy_photo(sqlite3 *db, const char *owner_column,
                             int owner_id, int photo_id,
                             const unsigned char *blob, size_t blob_size,
                             const char *filename, const char *mime,
                             bool set_caption, const char *caption, bool *found)
{
    *found = false;
    if (photo_id < 1 || !owner_is_valid(owner_column)) return false;

    /* A NULL parameter keeps the stored value (COALESCE picks the first
     * non-NULL). The caption has three states (keep, set, clear), so it gets
     * its own flag. The WHERE makes sure the photo is this owner's. We use
     * SQLite numbered parameters (?1, ?2) so that the bind calls match
     * their numbers */
    char sql[512];
    snprintf(sql, sizeof(sql),
             "INSERT INTO images (%s, role, blob, filename, mime, caption) "
             "SELECT %s, 'photo', COALESCE(?1, blob), COALESCE(?2, filename), "
             "COALESCE(?3, mime), CASE WHEN ?4 THEN ?5 ELSE caption END "
             "FROM images WHERE id = ?6 AND %s = ?7 AND role = 'photo';",
             owner_column, owner_column, owner_column);
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    /* Parameters that are never bound are NULL */
    if (blob != NULL) {
        sqlite3_bind_blob(stmt, 1, blob, (int)blob_size, SQLITE_STATIC);
    }

    if (filename != NULL) {
        sqlite3_bind_text(stmt, 2, filename, -1, SQLITE_STATIC);
    }

    if (mime != NULL) {
        sqlite3_bind_text(stmt, 3, mime, -1, SQLITE_STATIC);
    }

    sqlite3_bind_int64(stmt, 4, set_caption ? 1 : 0);
    if (caption != NULL) {
        sqlite3_bind_text(stmt, 5, caption, -1, SQLITE_STATIC);
    }

    sqlite3_bind_int64(stmt, 6, photo_id);
    sqlite3_bind_int64(stmt, 7, owner_id);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (ok) {
        /* A photo id of another owner copies nothing: not found */
        *found = sqlite3_changes(db) == 1;
    } else {
        printty_debug("failed to copy photo %i: %s\n", photo_id,
                      sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return ok;
}

bool librefish_db_delete_photos(sqlite3 *db, const char *owner_column,
                                int owner_id, int up_to_id)
{
    /* Removes exactly the old rows: with INTEGER PRIMARY KEY a new row gets
     * an id greater than the largest id in the whole table, so every row
     * added since has a higher id than any of the owner's previous photos */
    sqlite3_stmt *stmt =
        prepare_for(db, "DELETE FROM images WHERE ", owner_column,
                    " = ? AND role = 'photo' AND id <= ?;");
    if (stmt == NULL) return false;

    sqlite3_bind_int64(stmt, 1, owner_id);
    sqlite3_bind_int64(stmt, 2, up_to_id);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok) {
        printty_debug("failed to delete photos: %s\n", sqlite3_errmsg(db));
    }

    sqlite3_finalize(stmt);
    return ok;
}
