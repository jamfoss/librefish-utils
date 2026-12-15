/**
 * @file images.c
 * @brief The images of a fish, lure, bait or rod, from JSON to the
 *        database: "thumbnail", "primary_photo" and "photos". Every owner
 *        takes the same JSON, so one module serves all of them.
 *
 * The steps are the same as for any other input: read the JSON into a
 * librefish_images_input_t (librefish_images_add_json), load the files and
 * base64 (librefish_images_load), and only then write
 * (librefish_images_write), inside the caller's transaction.
 */

#include <errno.h>
#include <limits.h>
#include <ctype.h>
#include "commands.h"

/*
 * Structure:
 *      collect (input.c)       (load, write (inside transaction))
 *      librefish_images_add_json() ->
 *      librefish_images_load() ->
 *      librefish_images_write() ->
 *          thumbnail / primary_photo:  load_image() each ->
 *      write_single(thumbnail)
 *          add_single_json()           file: extension -> type
 *      write_single(primary_photo)
 *          add_photos_json()
 *      write_photos()
 *          each: path or object        base64 strip whitespace,
 *          read_image_object()         decode, check type+size
 */

bool librefish_images_is_key(const char *key)
{
    return strcmp(key, "thumbnail") == 0 || strcmp(key, "primary_photo") == 0 ||
           strcmp(key, "photos") == 0;
}

void librefish_images_free(librefish_images_input_t *in)
{
    free(in->thumbnail.blob);
    in->thumbnail.blob = NULL;
    free(in->primary_photo.blob);
    in->primary_photo.blob = NULL;

    for (int i = 0; i < in->photo_count; i++) {
        free(in->photos[i].blob);
        in->photos[i].blob = NULL;
    }
}

/*
 * -------- Reading the JSON --------
 */

/* Reads the members of an image object. Photos also take "caption", and
 * on modify, id (a stored photo to keep). Every text value points into
 * the JSON, which stays alive until the fish written */
/**
 * @brief Reads the members of an image object: "file" or "base64" (one, not
 *        both), "filename", "mime", and for photos "caption" and, on modify,
 *        "id" (a stored photo to keep). Unknown members are an error.
 *
 * Every text pointer set in @p img points into the JSON, which must stay
 * alive until the entry is written.
 *
 * @param key       The field, for messages.
 * @param object    The image object.
 * @param is_photo  true for an entry of "photos".
 * @param is_update true for modify (an object without data may keep or
 *                  rename the stored image).
 * @param img       Receives what was read.
 * @return false after reporting an error.
 * @par Callers
 *      images.c: add_photos_json(), images.c: add_single_json()
 */
static bool read_image_object(const char *key, const cJSON *object,
                              bool is_photo, bool is_update,
                              librefish_image_input_t *img)
{
    /* Every text pointer set below points INTO the JSON object, nothing is
     * copied: the caller's JSON must stay alive until the entry is written
     * (it does: add, modify and import own it for the whole write). An
     * unknown member is an error, so a typo such as "captoin" is reported
     * instead of being silently ignored. */
    const cJSON *member = NULL;
    cJSON_ArrayForEach(member, object)
    {
        const char *name = member->string;

        if (strcmp(name, "file") == 0 || strcmp(name, "filename") == 0 ||
            strcmp(name, "mime") == 0 || strcmp(name, "base64") == 0) {
            if (!cJSON_IsString(member) || member->valuestring[0] == '\0') {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "'%s' of %s expects a non-empty text value",
                                name, key);
                return false;
            }

            const char *value = member->valuestring;
            if (strcmp(name, "file") == 0) {
                img->path = value;
            } else if (strcmp(name, "filename") == 0) {
                img->filename = value;
            } else if (strcmp(name, "mime") == 0) {
                img->mime = value;
            } else {
                img->base64 = value;
            }
        } else if (is_photo && strcmp(name, "caption") == 0) {
            if (cJSON_IsNull(member)) {
                img->caption = NULL;
            } else if (cJSON_IsString(member)) {
                if (!librefish_common_check_text("caption",
                                                 member->valuestring)) {
                    return false;
                }

                img->caption = member->valuestring;
            } else {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "'caption' of %s expects text or null", key);
                return false;
            }

            img->caption_given = true;
        } else if (is_photo && strcmp(name, "id") == 0) {
            double id = member->valuedouble;
            if (!cJSON_IsNumber(member) || id < 1 || id > INT_MAX ||
                id != (double)(int)id) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "'id' of %s expects a photo id", key);
                return false;
            }

            /* On add, an id from another database (an export) means
             * nothing, the photo is new */
            img->id = is_update ? (int)id : 0;
        } else {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "unknown member '%s' in %s", name, key);
            librefish_error_hint(
                is_photo ? "a photo takes file, or filename, mime, and base64, "
                           "plus optional caption and id"
                         : "an image takes file, or filename, mime and base64");
            return false;
        }
    }

    if (img->path != NULL && img->base64 != NULL) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "%s has both 'file' and 'base64' - provide one", key);
        return false;
    }

    /* Without data, the object can only describe an image that is already
     * stored, a photo by its id, or the image slot itself on modify */
    bool keeps_stored = is_photo ? img->id > 0 : is_update;
    if (img->path == NULL && img->base64 == NULL && !keeps_stored) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE, "%s has no image data",
                        key);
        librefish_error_hint("give a file path, or the raw image as base64");
        return false;
    }

    return true;
}

/* thumbnail or primary_photo - a file path or an image object */
/**
 * @brief Reads "thumbnail" or "primary_photo": a file path, an image
 *        object, or null (clears it on modify).
 * @param img       The slot to fill.
 * @param key       "thumbnail" or "primary_photo".
 * @param item      The JSON value.
 * @param is_update true for modify.
 * @return false after reporting an error.
 * @par Callers
 *      images.c: librefish_images_add_json()
 */
static bool add_single_json(librefish_image_input_t *img, const char *key,
                            const cJSON *item, bool is_update)
{
    img->given = true;

    if (cJSON_IsString(item)) {
        if (!librefish_common_check_text(key, item->valuestring)) return false;
        img->path = item->valuestring;
        return true;
    }

    if (cJSON_IsObject(item)) {
        return read_image_object(key, item, false, is_update, img);
    }

    librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                    "field '%s' expects a file path or an image object", key);
    return false;
}

/**
 * @brief Reads "photos": the owner's whole photo list (at most
 *        LIBREFISH_MAX_PHOTOS), each a file path or an image object; on
 *        modify an object with "id" keeps a stored photo. null or [] removes
 *        them all.
 * @param in        The images input.
 * @param item      The JSON value.
 * @param is_update true for modify.
 * @return false after reporting an error (not a list, too many, a bad or
 *         repeated id ...).
 * @par Callers
 *      images.c: librefish_images_add_json()
 */
static bool add_photos_json(librefish_images_input_t *in, const cJSON *item,
                            bool is_update)
{
    if (!cJSON_IsArray(item)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "field 'photos' expects a list");
        return false;
    }

    in->photos_given = true;

    const cJSON *entry = NULL;
    cJSON_ArrayForEach(entry, item)
    {
        if (in->photo_count >= LIBREFISH_MAX_PHOTOS) {
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "too many photos (max %d)", LIBREFISH_MAX_PHOTOS);
            return false;
        }

        librefish_image_input_t *img = &in->photos[in->photo_count];
        img->given = true;

        if (cJSON_IsString(entry)) {
            if (!librefish_common_check_text("photos", entry->valuestring)) {
                return false;
            }

            img->path = entry->valuestring;
        } else if (cJSON_IsObject(entry)) {
            if (!read_image_object("a photo", entry, true, is_update, img)) {
                return false;
            }
        } else {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "each photo expects a file path or image object");
            return false;
        }

        for (int i = 0; i < in->photo_count && img->id > 0; i++) {
            if (in->photos[i].id == img->id) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "photo %i is listed more than once", img->id);
                return false;
            }
        }

        in->photo_count++;
    }

    return true;
}

bool librefish_images_add_json(librefish_images_input_t *in, const char *key,
                               const cJSON *item, bool is_update)
{
    bool is_thumbnail = strcmp(key, "thumbnail") == 0;
    bool is_primary = strcmp(key, "primary_photo") == 0;

    /* On add, null means not given; on modify it clears */
    if (cJSON_IsNull(item)) {
        if (!is_update) return true;
        if (is_thumbnail)
            in->clear_thumbnail = true;
        else if (is_primary)
            in->clear_primary_photo = true;
        else
            in->clear_photos = true;
        return true;
    }

    if (is_thumbnail) {
        return add_single_json(&in->thumbnail, key, item, is_update);
    }

    if (is_primary) {
        return add_single_json(&in->primary_photo, key, item, is_update);
    }

    return add_photos_json(in, item, is_update);
}

/*
 * -------- Loading the image data --------
 */

/**
 * @brief Copies base64 text without its whitespace, so line-wrapped base64
 *        (as many tools write it) decodes.
 * @param text       The base64 text.
 * @param length_out Receives the length of the copy.
 * @return A new string the caller frees with free(), or NULL when out of
 *         memory.
 * @par Callers
 *      images.c: load_image()
 */
static char *copy_base64_without_whitespace(const char *text,
                                            size_t *length_out)
{
    size_t length = strlen(text);
    char *copy = malloc(length + 1);
    if (copy == NULL) return NULL;

    size_t used = 0;
    for (size_t i = 0; i < length; i++) {
        if (!isspace((unsigned char)text[i])) {
            copy[used] = text[i];
            used++;
        }
    }

    copy[used] = '\0';
    *length_out = used;
    return copy;
}

/* Reads a file or decodes base64 into img->blob, then checks the type */
/**
 * @brief Loads one image's data: reads its file (type from the extension,
 *        which must match the bytes) or decodes its base64 (type from
 *        "mime" or the file name, which must match the bytes), and checks
 *        the size limit.
 * @param key The field, for messages.
 * @param img The image; its blob, size and mime are set.
 * @return false after reporting an error.
 * @par Callers
 *      images.c: librefish_images_load()
 */
static bool load_image(const char *key, librefish_image_input_t *img)
{
    /* Never trust the claim: neither the file extension nor the "mime"
     * member decides the type alone. The bytes must carry the matching
     * signature (librefish_util_verify_image_signature()), so a renamed
     * text file is refused. Base64 is size-checked BEFORE it is decoded,
     * so an oversized string is refused without allocating memory for it.
     * Only the base name of a path is ever stored, so local folder names
     * never reach the database or its exports. */
    if (img->path != NULL) {
        /* A file's type comes from its extension and must match its bytes */
        const char *mime = librefish_util_mime_from_extension(img->path);
        if (mime == NULL) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "unsupported image format for %s: %s", key,
                            img->path);
            librefish_error_hint(
                "images can only be .png, .jpg, .jpeg, or .webp files");
            return false;
        }

        img->blob = librefish_util_read_binary_file(
            img->path, LIBREFISH_IMAGE_MAX, &img->blob_size);
        if (img->blob == NULL) {
            int saved_errno = errno;
            librefish_common_file_error(saved_errno, "cannot read %s '%s'", key,
                                        img->path);
            if (saved_errno == EFBIG) {
                librefish_error_hint("an image can only be up to %d MB",
                                     LIBREFISH_IMAGE_MAX / (1024 * 1024));
            }

            return false;
        }

        if (!librefish_util_verify_image_signature(img->blob, img->blob_size,
                                                   mime)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "%s file content does not match its extension: %s",
                            key, img->path);
            return false;
        }

        img->mime = mime; /* static string */
        if (img->filename == NULL) img->filename = img->path;
    } else if (img->base64 != NULL) {
        /* 4 base64 characters holds 3 bytes, refuse oversized data before
         * allocating memory for it. Line breaks and spaces are not data,
         * drop them first so the size check below counts only base64
         * characters */
        size_t length = 0;
        char *compact = copy_base64_without_whitespace(img->base64, &length);
        if (compact == NULL) {
            librefish_error(LIBREFISH_ERROR_NO_MEMORY,
                            "cannot read the base64 data of %s", key);
            return false;
        }

        if (length > ((size_t)LIBREFISH_IMAGE_MAX / 3 + 1) * 4) {
            free(compact);
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "%s is over the %d MB image limit", key,
                            LIBREFISH_IMAGE_MAX / (1024 * 1024));
            return false;
        }

        img->blob = b64lite_decode(compact, length, &img->blob_size);
        free(compact);

        if (img->blob == NULL || img->blob_size == 0) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "the base64 data of %s is not valid", key);
            return false;
        }

        if (img->blob_size > LIBREFISH_IMAGE_MAX) {
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "%s is over the %d MB limit", key,
                            LIBREFISH_IMAGE_MAX / (1024 * 1024));
            return false;
        }

        /* Read the actual MIME data from the blob, check it - if the user
         * supplied a mime type on their own we check to ensure that it
         * matches what the blobs is, if no mime type is supplied then the
         * header is used, if the header cannot be read or mime type cannot
         * be determined we hard fail. */
        const char *actual =
            librefish_util_mime_from_data(img->blob, img->blob_size);

        if (img->mime != NULL) {
            /* A given mime is verified against the real type */
            if (actual == NULL || strcmp(img->mime, actual) != 0) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "image MIME type mismatch for '%s' - image is "
                                "type %s, received %s",
                                key, actual != NULL ? actual : "not an image",
                                img->mime);
                librefish_error_hint("accepted image types are 'image/png', "
                                     "'image/jpeg' and 'image/webp'");
                return false;
            }
        } else {
            /* Otherwise the detected type is used */
            if (actual == NULL || !librefish_util_mime_is_image(actual)) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "image MIME type not detected for '%s'", key);
                return false;
            }

            img->mime = actual;
        }

        if (img->filename == NULL && img->id == 0) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "%s needs a filename", key);
            return false;
        }
    }

    if (img->path == NULL && img->base64 == NULL &&
        librefish_util_mime_is_image(img->mime))
        img->mime = NULL;

    if (img->mime != NULL && !librefish_util_mime_is_image(img->mime)) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "unsupported image type for %s: %s", key, img->mime);
        librefish_error_hint("the image types allowed are image/png, "
                             "image/jpeg, and image/webp");
        return false;
    }

    /* Only the name of a file is kept, never where it was */
    if (img->filename != NULL) {
        img->filename = librefish_util_basename(img->filename);
        if (!librefish_common_check_text("filename", img->filename)) {
            return false;
        }
    }

    return true;
}

bool librefish_images_load(librefish_images_input_t *in)
{
    if (in->thumbnail.given && !load_image("thumbnail", &in->thumbnail)) {
        return false;
    }

    if (in->primary_photo.given &&
        !load_image("primary_photo", &in->primary_photo)) {
        return false;
    }

    for (int i = 0; i < in->photo_count; i++) {
        char key[32];
        snprintf(key, sizeof(key), "photo %d", i + 1);
        if (!load_image(key, &in->photos[i])) return false;
    }

    printty_debug("loaded %d photo(s)\n", in->photo_count);
    return true;
}

/*
 * -------- Writing --------
 */

/**
 * @brief Writes a thumbnail or primary photo: new data replaces the stored
 *        image, an object without data renames the stored one (which must
 *        exist), and a clear removes it.
 * @param db           An open connection, inside the caller's transaction.
 * @param img          What was given.
 * @param clear        true when it was given as null.
 * @param role         "thumbnail" or "primary_photo".
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param owner_label  "fish 3", "rod 2" ..., for messages.
 * @return false after reporting an error.
 * @par Callers
 *      images.c: librefish_images_write()
 */
static bool write_single(sqlite3 *db, const librefish_image_input_t *img,
                         bool clear, const char *role, const char *owner_column,
                         int owner_id, const char *owner_label)
{
    /* Three cases: new data replaces the stored image; an object WITHOUT
     * data only renames the stored one, which must exist (otherwise the
     * database would keep a file name for an image it does not have);
     * null clears it. Nothing given: nothing to do. */
    if (clear) {
        if (librefish_db_image_clear(db, owner_column, owner_id, role)) {
            return true;
        }

        librefish_common_db_error(db, "failed to remove the %s of %s", role,
                                  owner_label);
        return false;
    }

    if (!img->given) return true;

    if (img->blob != NULL) {
        if (librefish_db_image_set(db, owner_column, owner_id, role, img->blob,
                                   img->blob_size, img->filename, img->mime)) {
            return true;
        }

        librefish_common_db_error(db, "failed to save the %s of %s", role,
                                  owner_label);
        return false;
    }

    int changed = librefish_db_image_rename(db, owner_column, owner_id, role,
                                            img->filename, img->mime);
    if (changed < 0) {
        librefish_common_db_error(db, "failed to change the %s of %s", role,
                                  owner_label);
        return false;
    }

    if (changed == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE, "%s has no %s to keep",
                        owner_label, role);
        librefish_error_hint("give a file path, or the image as base64");
        return false;
    }

    return true;
}

/**
 * @brief Replaces an owner's photo list: adds the new list in order (a kept
 *        photo is copied, so it moves to its new position), then deletes
 *        every photo the owner had before. New rows always get higher ids,
 *        so "id <= the old highest id" is exactly the old rows.
 * @param db           An open connection, inside the caller's transaction.
 * @param in           The images input.
 * @param owner_column The owner's column in images.
 * @param owner_id     The owner's id.
 * @param owner_label  For messages.
 * @return false after reporting an error.
 * @par Callers
 *      images.c: librefish_images_write()
 */
static bool write_photos(sqlite3 *db, const librefish_images_input_t *in,
                         const char *owner_column, int owner_id,
                         const char *owner_label)
{
    /* This function uses the following logic for tracking the photo list:
     *      Remember the 'old_max', which is the highest photo id that the
     *      owner has now (photos_max_id).
     *
     *      Add the new list in order, a kept photo id is copied so it
     *      ends up at its new position with a new id -> add_photo.
     *      Reordering the list ensures we track the existing photos and
     *      don't remove them by copying + reassigning with new IDs
     *      higher than what was already there.
     *
     *      Delete every photo with the (old) id <= old_max -> delete_photos
     *      which cleans up the old rows leaving only the new add and copies.
     */
    if (!in->photos_given && !in->clear_photos) return true;

    int old_max = librefish_db_photos_max_id(db, owner_column, owner_id);
    if (old_max < 0) {
        librefish_common_db_error(db, "failed to read the photos of %s",
                                  owner_label);
        return false;
    }

    for (int i = 0; i < in->photo_count; i++) {
        const librefish_image_input_t *p = &in->photos[i];

        if (p->id > 0) {
            bool found = false;
            if (!librefish_db_copy_photo(db, owner_column, owner_id, p->id,
                                         p->blob, p->blob_size, p->filename,
                                         p->mime, p->caption_given, p->caption,
                                         &found)) {
                librefish_common_db_error(db, "failed to save photo %i", p->id);
                return false;
            }

            if (!found) {
                librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                                "photo %i is not a photo of %s", p->id,
                                owner_label);
                /* "fish_id" -> 'librefish view 4', "rod_id" -> 'librefish rod
                 * view 1' */
                char noun[16];
                snprintf(noun, sizeof(noun), "%.*s",
                         (int)strcspn(owner_column, "_"), owner_column);
                if (strcmp(noun, "fish") == 0) {
                    librefish_error_hint("'" PROGRAM_NAME
                                         " fish view %i' lists the photo ids",
                                         owner_id);
                } else {
                    librefish_error_hint("'" PROGRAM_NAME
                                         " %s view %i' lists the photo ids",
                                         noun, owner_id);
                }

                return false;
            }
        } else if (!librefish_db_add_photo(db, owner_column, owner_id, p->blob,
                                           p->blob_size, p->filename, p->mime,
                                           p->caption_given ? p->caption
                                                            : NULL)) {
            librefish_common_db_error(db, "failed to add photo %d", i + 1);
            return false;
        }
    }

    if (old_max > 0 &&
        !librefish_db_delete_photos(db, owner_column, owner_id, old_max)) {
        librefish_common_db_error(db, "failed to remove the old photos");
        return false;
    }

    return true;
}

bool librefish_images_write(sqlite3 *db, const librefish_images_input_t *in,
                            const char *owner_column, int owner_id,
                            const char *owner_label)
{
    /* One function for every owner (fish, lure, bait, rod): the owner is
     * just its column in the images table plus its id, so the same code
     * writes them all. Order: thumbnail, primary photo, then the photo
     * list; all inside the caller's transaction. */
    if (!write_single(db, &in->thumbnail, in->clear_thumbnail, "thumbnail",
                      owner_column, owner_id, owner_label)) {
        return false;
    }

    if (!write_single(db, &in->primary_photo, in->clear_primary_photo,
                      "primary_photo", owner_column, owner_id, owner_label)) {
        return false;
    }

    return write_photos(db, in, owner_column, owner_id, owner_label);
}
