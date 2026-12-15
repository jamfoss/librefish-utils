/**
 * @file util.c
 * @brief Helpers that do not touch the database: file reading and writing,
 *        image type detection, temporary paths, the editor, and value
 *        parsing. See util.h for each function.
 */

#ifndef _POSIX_C_SOURCE
/** @brief Exposes the POSIX functions (fork, execlp, getpid ...) under
 * -std=c99. */
#  define _POSIX_C_SOURCE 200809L /* Expose POSIX functions for C99 */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <ctype.h>
#include <sys/stat.h>

#include "util.h"
#include "style.h"

#ifdef _WIN32
#  include <process.h>
#else
#  include <unistd.h>
#  include <sys/types.h>
#  include <sys/wait.h>
#endif

#ifndef S_ISREG
/** @brief Fallback for systems whose sys/stat.h lacks S_ISREG. */
#  define S_ISREG(mode) (((mode) & S_IFMT) == S_IFREG)
#endif

const char *librefish_util_basename(const char *path)
{
    if (path == NULL) return NULL;

    const char *slash = strrchr(path, '/');
    const char *backslash = strrchr(path, '\\');
    const char *last = slash;

    if (backslash != NULL && (last == NULL || backslash > last)) {
        last = backslash;
    }

    return (last != NULL) ? last + 1 : path;
}

const char *librefish_util_mime_from_data(const unsigned char *data,
                                          size_t data_size)
{
    if (data == NULL) return NULL;

    static const unsigned char png[8] = {0x89, 0x50, 0x4E, 0x47,
                                         0x0D, 0x0A, 0x1A, 0x0A};
    static const unsigned char jpeg[3] = {0xFF, 0xD8, 0xFF};

    if (data_size >= sizeof(png) && memcmp(data, png, sizeof(png)) == 0) {
        return "image/png";
    }

    if (data_size >= sizeof(jpeg) && memcmp(data, jpeg, sizeof(jpeg)) == 0) {
        return "image/jpeg";
    }

    if (data_size >= 12 && memcmp(data, "RIFF", 4) == 0 &&
        memcmp(data + 8, "WEBP", 4) == 0) {
        return "image/webp";
    }

    return NULL;
}

bool librefish_util_verify_image_signature(const unsigned char *data,
                                           size_t data_size,
                                           const char *expected_mime)
{
    if (data == NULL || expected_mime == NULL) return false;

    const char *actual = librefish_util_mime_from_data(data, data_size);
    return actual != NULL && strcmp(actual, expected_mime) == 0;
}

bool librefish_util_mime_is_image(const char *mime)
{
    return mime != NULL &&
           (strcmp(mime, "image/png") == 0 || strcmp(mime, "image/jpeg") == 0 ||
            strcmp(mime, "image/webp") == 0);
}

const char *librefish_util_mime_from_extension(const char *filename)
{
    if (filename == NULL) return NULL;

    const char *dot = strrchr(filename, '.');
    if (dot == NULL) return NULL;

    char ext[16];
    size_t i = 0;
    for (const char *p = dot + 1; *p != '\0' && i < sizeof(ext) - 1; p++, i++) {
        ext[i] = (char)tolower((unsigned char)*p);
    }

    ext[i] = '\0';

    /* Note: PNG files are preferred for thumbnail photos and primary photos,
     * because they are most commonly associated with transparent background
     * fills which work best at every level of image display. JPEG and WEBP
     * are more preferential for actual photos or the primary photos of
     * non-fish tables, such as rods, baits, lures, etc. */
    if (strcmp(ext, "jpg") == 0 || strcmp(ext, "jpeg") == 0) {
        return "image/jpeg";
    }

    if (strcmp(ext, "png") == 0) {
        return "image/png";
    }

    if (strcmp(ext, "webp") == 0) {
        return "image/webp";
    }

    return NULL;
}

bool librefish_util_write_string_to_file(const char *path, const char *content)
{
    FILE *f = fopen(path, "w");
    if (f == NULL) {
        int saved_errno = errno; /* Keep reason for the caller */
        printty_debug("failed to open file for write: %s\n", path);
        errno = saved_errno;
        return false;
    }

    size_t len = strlen(content);
    size_t written = fwrite(content, 1, len, f);
    int saved_errno = errno;

    if (fclose(f) != 0) {
        saved_errno = errno;
        printty_debug("failed to close file: %s\n", path);
        errno = saved_errno != 0 ? saved_errno : EIO;
        return false;
    }

    if (written != len) {
        printty_debug("failed to write entire file: %s\n", path);
        errno = saved_errno != 0 ? saved_errno : EIO;
        return false;
    }

    return true;
}

bool librefish_util_launch_editor(const char *editor, const char *filepath)
{
#ifdef _WIN32
    const char *argv[] = {editor, filepath, NULL};
    intptr_t result = _spawnvp(_P_WAIT, editor, argv);
    if (result == -1) {
        printty_debug("failed to launch editor: %s\n", editor);
        return false;
    }

    if (result != 0) {
        printty_debug("editor %s exited with errors\n", editor);
        return false;
    }
#else
    pid_t pid = fork();

    if (pid < 0) {
        printty_debug("failed to fork process for editor: %s\n",
                      strerror(errno));
        return false;
    }

    if (pid == 0) {
        /* Child process replaces itself with the editor program entirely */
        execlp(editor, editor, filepath, (char *)NULL);

        printty_debug("failed to launch editor: %s - %s\n", editor,
                      strerror(errno));
        _exit(127);
    }

    /* Parent process blocks and waits, the child process should already be
     * running the editor, not this code anymore */
    int status;
    if (waitpid(pid, &status, 0) < 0) {
        printty_debug("failed to wait for editor process %s\n",
                      strerror(errno));
        return false;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        printty_debug("editor %s exited with errors\n", editor);
        return false;
    }
#endif
    return true;
}

bool librefish_util_parse_geo_area_json(cJSON *obj, geo_area_t *out)
{
    cJSON *lati_item = cJSON_GetObjectItem(obj, "latitude");
    cJSON *longi_item = cJSON_GetObjectItem(obj, "longitude");
    cJSON *radius_item = cJSON_GetObjectItem(obj, "radius_meters");

    if (lati_item == NULL || !cJSON_IsNumber(lati_item) || longi_item == NULL ||
        !cJSON_IsNumber(longi_item) || radius_item == NULL ||
        !cJSON_IsNumber(radius_item)) {
        printty_debug("invalid geo area entry: missing or non-numeric "
                      "latitude/longitude/radius_meters\n");
        return false;
    }

    out->latitude = lati_item->valuedouble;
    out->longitude = longi_item->valuedouble;
    out->radius_meters = radius_item->valuedouble;

    cJSON *label_item = cJSON_GetObjectItem(obj, "label");
    if (label_item != NULL && cJSON_IsString(label_item)) {
        snprintf(out->label, sizeof(out->label), "%s", label_item->valuestring);
    } else {
        out->label[0] = '\0';
    }

    cJSON *country_item = cJSON_GetObjectItem(obj, "country");
    if (country_item != NULL && cJSON_IsString(country_item)) {
        snprintf(out->country, sizeof(out->country), "%s",
                 country_item->valuestring);
    } else {
        out->country[0] = '\0';
    }

    return true;
}

bool librefish_util_get_temp_file_path(char *out, size_t out_size,
                                       bool use_cwd_fallback)
{
    const char *dir = NULL;

    /* If the write to the temporary directory on any system fails, then
     * the fallback (cwd) is used during the second pass in
     * librefish_common_edit_text() so that inability to write to tmp
     * doesn't stop the program. */
    if (use_cwd_fallback) {
        dir = ".";
    } else {
#ifdef _WIN32
        dir = getenv("TEMP");
        if (dir == NULL || dir[0] == '\0') dir = getenv("TMP");
#else
        dir = getenv("TMPDIR");
        if (dir == NULL || dir[0] == '\0') dir = "/tmp";
#endif
        if (dir == NULL || dir[0] == '\0') dir = ".";
    }

#ifdef _WIN32
    int pid = _getpid();
#else
    int pid = getpid();
#endif

    int n = snprintf(out, out_size, "%s/librefish_edit_%d.tmp.json", dir, pid);
    if (n < 0 || (size_t)n >= out_size) {
        printty_debug("failed to build temp file path\n");
        return false;
    }

    return true;
}

/* Bug fix from pre-v1 fuzz tests: ensure we are not getting FIFO or special
 * files passed to the program that would cause it to indefinitely hang or
 * crash with potentially abnormal results. For example, passing /dev/urandom
 * causes an obvious 'hang indefinitely' */
/**
 * @brief Tells whether a path is a regular file, so the readers never open a
 *        FIFO or device.
 *
 * Bug fix from the pre-v1 fuzz tests: a FIFO or special file passed as an
 * input made the program hang (for example /dev/urandom never ends).
 *
 * @param path The path to check.
 * @return true for a regular file; false with errno set by stat(), or to
 *         EINVAL for anything that is not a regular file.
 * @par Callers
 *      util.c: librefish_util_read_binary_file(),
 *      util.c: librefish_util_read_text_file()
 */
static bool is_regular_file(const char *path)
{
    struct stat info;
    if (stat(path, &info) != 0) return false; /* errno is set by stat() */

    if (!S_ISREG(info.st_mode)) {
        printty_debug("not a regular file: %s\n", path);
        errno = EINVAL;
        return false;
    }

    return true;
}

char *librefish_util_read_text_file(const char *path)
{
    if (!is_regular_file(path)) return NULL;

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        int saved_errno = errno; /* Keep reason for the caller */
        printty_debug("failed to open file: %s\n", path);
        errno = saved_errno;
        return NULL;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        printty_debug("cannot read file: %s\n", path);
        fclose(f);
        errno = EIO;
        return NULL;
    }

    long file_size = ftell(f);
    if (file_size < 0 || file_size > LIBREFISH_FILE_MAX) {
        printty_debug(
            "cannot read file (unknown size, or over %d MB limit): %s\n",
            LIBREFISH_FILE_MAX / (1024 * 1024), path);
        fclose(f);
        errno = (file_size < 0) ? EIO : EFBIG;
        return NULL;
    }

    /* Rewind back to the start, measuring size moved the read position
     * but didn't read anything yet */
    fseek(f, 0, SEEK_SET);

    char *buffer = malloc(file_size + 1); /* Factor in null terminator */
    if (buffer == NULL) {
        printty_debug("failed to allocate memory for file contents\n");
        fclose(f);
        errno = ENOMEM;
        return NULL;
    }

    /* (destination, size of one item in bytes, how many items, file) */
    size_t bytes_read = fread(buffer, 1, file_size, f);
    fclose(f);

    if ((long)bytes_read != file_size) {
        printty_debug("failed to read entire file: %s\n", path);
        free(buffer);
        errno = EIO;
        return NULL;
    }

    buffer[file_size] = '\0';
    return buffer;
}

char *librefish_util_read_text_stdin(void)
{
    /* stdin has no size to measure so we read it as chunks into a buffer
     * that doubles when it grows to be full */
    size_t capacity = 64 * 1024;
    size_t used = 0;
    char *buffer = malloc(capacity);
    if (buffer == NULL) {
        errno = ENOMEM;
        return NULL;
    }

    while (true) {
        if (used + 1 >= capacity) {
            if (capacity >= (size_t)LIBREFISH_FILE_MAX) {
                printty_debug("stdin is over the %d MB file limit\n",
                              LIBREFISH_FILE_MAX / (1024 * 1024));
                free(buffer);
                errno = EFBIG;
                return NULL;
            }

            char *bigger = realloc(buffer, capacity * 2);
            if (bigger == NULL) {
                free(buffer);
                errno = ENOMEM;
                return NULL;
            }

            buffer = bigger;
            capacity *= 2;
        }

        size_t n = fread(buffer + used, 1, capacity - used - 1, stdin);
        used += n;
        if (n == 0) break;
    }

    if (ferror(stdin)) {
        free(buffer);
        errno = EIO;
        return NULL;
    }

    buffer[used] = '\0';
    return buffer;
}

unsigned char *librefish_util_read_binary_file(const char *path, long max_size,
                                               size_t *out_size)
{
    if (!is_regular_file(path)) return NULL;

    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        int saved_errno = errno; /* Keep reason for the caller */
        printty_debug("failed to open file: %s\n", path);
        errno = saved_errno;
        return NULL;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        printty_debug("cannot read file: %s\n", path);
        fclose(f);
        errno = EIO;
        return NULL;
    }

    long file_size = ftell(f);
    if (file_size < 0 || file_size > max_size) {
        printty_debug(
            "cannot read file (unknown size, or over %ld MB limit): %s\n",
            max_size / (1024 * 1024), path);
        fclose(f);
        errno = (file_size < 0) ? EIO : EFBIG;
        return NULL;
    }

    fseek(f, 0, SEEK_SET);

    if (file_size <= 0) {
        printty_debug("image file is empty or unreadable: %s\n", path);
        fclose(f);
        errno = EIO;
        return NULL;
    }

    unsigned char *buffer = malloc((size_t)file_size);
    if (buffer == NULL) {
        printty_debug("failed to allocate memory for image file contents\n");
        fclose(f);
        errno = ENOMEM;
        return NULL;
    }

    size_t bytes_read = fread(buffer, 1, (size_t)file_size, f);
    fclose(f);

    if (bytes_read != (size_t)file_size) {
        printty_debug("failed to read entire image file: %s\n", path);
        free(buffer);
        errno = EIO;
        return NULL;
    }

    *out_size = bytes_read;
    return buffer;
}

bool librefish_util_parse_units(const char *raw_units_flag, output_unit_t *out)
{
    if (raw_units_flag == NULL || out == NULL) return false;

    if (strcmp(raw_units_flag, "metric") == 0 ||
        strcmp(raw_units_flag, "METRIC") == 0) {
        *out = OUTPUT_UNITS_METRIC;
        return true;
    } else if (strcmp(raw_units_flag, "imperial") == 0 ||
               strcmp(raw_units_flag, "IMPERIAL") == 0) {
        *out = OUTPUT_UNITS_IMPERIAL;
        return true;
    } else if (strcmp(raw_units_flag, "both") == 0 ||
               strcmp(raw_units_flag, "BOTH") == 0) {
        *out = OUTPUT_UNITS_BOTH;
        return true;
    }

    return false;
}

bool librefish_util_parse_months_json(const cJSON *array, unsigned int *out)
{
    if (array == NULL || out == NULL) {
        printty_debug("one or more NULL values passed to function call\n");
        return false;
    }

    int count = cJSON_GetArraySize(array);
    if (!cJSON_IsArray(array) || count <= 0) {
        printty_debug(
            "input parameter is not a valid JSON array or is empty\n");
        return false;
    }

    const cJSON *month = NULL;
    unsigned int mask = 0;

    cJSON_ArrayForEach(month, array)
    {
        if (!cJSON_IsNumber(month)) {
            printty_debug("JSON array item is not a number\n");
            return false;
        }

        double v = month->valuedouble;
        if (v < 1 || v > 12 || v != (double)(int)v) {
            printty_debug(
                "conditional check(s) failed for JSON array value: %g\n", v);
            return false;
        }

        /* Each month is one bit, a bit that is already set means the month
         * was listed twice or more and we reject that */
        unsigned int bit = 1u << ((int)v - 1);
        if (mask & bit) {
            printty_debug("month %g is listed more than once\n", v);
            return false;
        }

        mask |= bit;
    }

    *out = mask;
    return true;
}
