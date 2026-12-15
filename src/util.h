/**
 * @file util.h
 * @brief Helpers that do not touch the database: reading and writing files,
 *        recognizing image types, temporary paths, launching the user's
 *        text editor, and parsing a few values (geo areas, units, months).
 *
 * The readers report failures through errno (never by printing), so the
 * caller can turn them into a precise error with
 * librefish_common_file_error(). Size limits are the macros below.
 */
#ifndef LIBREFISH_UTIL_H
#define LIBREFISH_UTIL_H

/** @brief Largest text file read (JSON input, imports): 256 MiB. */
#define LIBREFISH_FILE_MAX   (256 * 1024 * 1024)
/** @brief Largest image file accepted for a thumbnail or photo: 10 MiB. */
#define LIBREFISH_IMAGE_MAX  (10 * 1024 * 1024)
/** @brief Most photos one entry can have. */
#define LIBREFISH_MAX_PHOTOS 10

#include <stdbool.h>
#include <stddef.h>
#include "db.h"
#include "output.h"
#include "../vendor/cJSON.h"

/* ------------ Files ------------ */

/**
 * @brief Reads a whole text file into a new, NUL-terminated string.
 *
 * Only regular files are read: a FIFO, device or directory (/dev/urandom,
 * a named pipe) is refused instead of hanging the program.
 *
 * @param path The file to read.
 * @return A new string the caller frees with free(), or NULL with errno
 *         set: EINVAL (not a regular file), EFBIG (over
 *         LIBREFISH_FILE_MAX), ENOMEM, EIO, or the open() reason.
 * @par Callers
 *      common.c: librefish_common_edit_text(),
 *      common.c: librefish_common_read_fish_json(),
 *      import.c: read_import_file()
 */
char *librefish_util_read_text_file(const char *path);

/**
 * @brief Reads all of standard input into a new, NUL-terminated string
 *        (for '--from -' and '-' as an import file).
 * @return A new string the caller frees with free(), or NULL with errno
 *         set: EFBIG (over LIBREFISH_FILE_MAX), ENOMEM or EIO.
 * @par Callers
 *      common.c: librefish_common_read_fish_json(),
 *      import.c: read_import_file()
 */
char *librefish_util_read_text_stdin(void);

/**
 * @brief Reads a whole binary file (an image) into a new buffer.
 *
 * Only regular, non-empty files are read.
 *
 * @param path     The file to read.
 * @param max_size The largest size accepted, in bytes.
 * @param out_size Receives the number of bytes read.
 * @return A new buffer the caller frees with free() (not NUL-terminated),
 *         or NULL with errno set: EINVAL (not a regular file), EFBIG (over
 *         @p max_size), EIO (empty or unreadable), ENOMEM, or the open()
 *         reason.
 * @par Callers
 *      images.c: load_image(), import.c: stored_form()
 */
unsigned char *librefish_util_read_binary_file(const char *path, long max_size,
                                               size_t *out_size);

/**
 * @brief Writes a string to a file, replacing what the file held.
 * @param path    The file to write; created when it does not exist.
 * @param content The NUL-terminated text to write.
 * @return true on success; false with errno set to the open, write or
 *         close failure (EIO when the system gave no reason).
 * @par Callers
 *      common.c: librefish_common_edit_text(), export.c: write_export(),
 *      template.c: librefish_command_template()
 */
bool librefish_util_write_string_to_file(const char *path, const char *content);

/**
 * @brief The last part of a path, after the last '/' or '\\'.
 * @param path A path; may be NULL.
 * @return A pointer into @p path (not a copy), @p path itself when it has
 *         no separator, or NULL for NULL.
 * @par Callers
 *      images.c: load_image(), import.c: stored_form()
 */
const char *librefish_util_basename(const char *path);

/**
 * @brief The image type a file name's extension stands for (case
 *        insensitive).
 * @param filename A file name or path.
 * @return "image/jpeg" (.jpg, .jpeg), "image/png" (.png), "image/webp"
 *         (.webp), or NULL for any other or no extension.
 * @par Callers
 *      images.c: load_image(), import.c: stored_form()
 */
const char *librefish_util_mime_from_extension(const char *filename);

/**
 * @brief The image type of some bytes, from their file signature (the
 *        "magic numbers" at the start: PNG, JPEG, or RIFF....WEBP).
 * @param data      The bytes; may be NULL.
 * @param data_size How many bytes @p data holds.
 * @return "image/png", "image/jpeg", "image/webp", or NULL when none
 *         matches.
 * @par Callers
 *      images.c: load_image(), import.c: stored_form(),
 *      util.c: librefish_util_verify_image_signature()
 */
const char *librefish_util_mime_from_data(const unsigned char *data,
                                          size_t data_size);

/**
 * @brief Tells whether a type is one of the supported image types.
 * @param mime A type such as "image/png"; may be NULL.
 * @return true for image/png, image/jpeg and image/webp.
 * @par Callers
 *      images.c: load_image()
 */
bool librefish_util_mime_is_image(const char *mime);

/**
 * @brief Checks that some bytes really are the image type they claim, so a
 *        renamed file (a text file called photo.png) is refused.
 * @param data          The bytes.
 * @param data_size     How many bytes @p data holds.
 * @param expected_mime The claimed type, e.g. from the file extension.
 * @return true when the bytes' signature gives exactly @p expected_mime.
 * @par Callers
 *      images.c: load_image()
 */
bool librefish_util_verify_image_signature(const unsigned char *data,
                                           size_t data_size,
                                           const char *expected_mime);

/* ------------ Temp files and editor call ------------ */

/**
 * @brief Builds the path of the file the editor opens:
 *        DIR/librefish_edit_PID.tmp.json.
 *
 * DIR is $TMPDIR (or /tmp) on POSIX and %TEMP% (or %TMP%) on Windows, or
 * "." with @p use_cwd_fallback. The name is predictable (only the process
 * id changes), so callers must not rely on it being private.
 *
 * @param out              Receives the path.
 * @param out_size         The size of @p out.
 * @param use_cwd_fallback true to use the current directory instead.
 * @return false when the path does not fit in @p out.
 * @par Callers
 *      common.c: librefish_common_edit_text(),
 *      template.c: librefish_command_template()
 */
bool librefish_util_get_temp_file_path(char *out, size_t out_size,
                                       bool use_cwd_fallback);

/**
 * @brief Opens a file in a text editor and waits until it closes.
 *
 * The editor is started directly (fork() and execlp() on POSIX,
 * _spawnvp() on Windows), never through a shell, so its name cannot inject
 * commands. That also means @p editor must be a program name or path
 * alone: "code --wait" is looked up as one program name.
 *
 * @param editor   The program to run, found through PATH.
 * @param filepath The file to open.
 * @return true when the editor ran and exited with status 0.
 * @par Callers
 *      common.c: librefish_common_edit_text(),
 *      template.c: librefish_command_template()
 */
bool librefish_util_launch_editor(const char *editor, const char *filepath);

/* ------------ Parsing values ------------ */

/**
 * @brief Reads one geo area object: {"latitude", "longitude",
 *        "radius_meters", and optional "label" and "country"}.
 *
 * Checks only that the three numbers are present and are numbers; their
 * ranges are checked by the database's CHECK rules. Text longer than the
 * struct's fields is cut.
 *
 * @param obj A JSON object.
 * @param out Filled on success.
 * @return false when a number is missing or is not a number.
 * @par Callers
 *      input.c: add_geo_json()
 */
bool librefish_util_parse_geo_area_json(cJSON *obj, geo_area_t *out);

/**
 * @brief Parses a --units or LIBREFISH_UNITS value.
 * @param raw_units_flag "metric", "imperial" or "both", all lowercase or
 *                       all uppercase.
 * @param out            Receives the units on success.
 * @return false for anything else, or a NULL argument.
 * @par Callers
 *      main.c: main()
 */
bool librefish_util_parse_units(const char *raw_units_flag, output_unit_t *out);

/**
 * @brief Turns a JSON list of month numbers into a bitmask: bit 0 is
 *        January ... bit 11 is December ([1, 12] is 0x801).
 * @param array A JSON array of whole numbers 1 to 12, each at most once.
 * @param out   Receives the mask on success.
 * @return false for an empty list, a non-number, a fraction, a value out
 *         of 1-12, or a month listed twice.
 * @par Callers
 *      input.c: resolve_json_value()
 */
bool librefish_util_parse_months_json(const cJSON *array, unsigned int *out);
#endif
