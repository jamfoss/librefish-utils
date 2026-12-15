/**
 * @file error.c
 * @brief The status table (exit code, JSON name, message) and the recording
 *        of the run's first error. See error.h.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "error.h"
#include "output.h"
#include "style.h"
#include "../vendor/cJSON.h"

/* Status table ties each row to its enum value */
/** @brief What each status means to the outside world. */
typedef struct {
    int exit_code; /**< the process exit code */
    const char *name; /**< the JSON "code", e.g. "not_found" */
    const char *message; /**< the default message, e.g. "not found" */
} status_info_t;

/**
 * @brief One row per status. The designated initializers ([LIBREFISH_OK] =
 *        ...) tie each row to its enum value, whatever the order.
 */
static const status_info_t status_table[LIBREFISH_STATUS_COUNT] = {
    [LIBREFISH_OK] = {0, "ok", "success"},
    [LIBREFISH_ERROR_USAGE] = {2, "usage", "invalid argument provided"},
    [LIBREFISH_ERROR_INVALID_VALUE] = {4, "invalid_value", "invalid value"},
    [LIBREFISH_ERROR_TOO_LARGE] = {4, "too_large", "input is too large"},
    [LIBREFISH_ERROR_NOT_FOUND] = {3, "not_found", "not found"},
    [LIBREFISH_ERROR_DUPLICATE] = {5, "duplicate", "already exists"},
    [LIBREFISH_ERROR_DATABASE] = {1, "database", "database error"},
    [LIBREFISH_ERROR_FILE_NOT_FOUND] = {1, "file_not_found",
                                        "file or directory does not exist"},
    [LIBREFISH_ERROR_PERMISSION] = {1, "permission", "permission denied"},
    [LIBREFISH_ERROR_FILE_IO] = {1, "file_io", "input/output failure"},
    [LIBREFISH_ERROR_NO_MEMORY] = {1, "no_memory", "out of memory"},
    [LIBREFISH_ERROR_EDITOR] = {1, "editor", "editor failed or was not found"},
    [LIBREFISH_ERROR_INTERNAL] = {1, "internal", "internal error"}};

/* Returns the row for st, or NULL when st is out of range or has no
 * designated row. Cast the enum to int type so that our negative return
 * values work as expected */
/**
 * @brief Finds the table row of a status.
 *
 * The enum is cast to int for the range check: an enum's underlying type
 * may be unsigned, and a negative value must still be caught.
 *
 * @param st Any status, in range or not.
 * @return The row, or NULL when @p st is out of range or has no row.
 * @par Callers
 *      common.c: librefish_common_resolve_target(),
 *      error.c: librefish_error_exit_code_for(),
 *      error.c: librefish_error_message(), error.c: librefish_error_name(),
 *      input.c: add_clear(), input.c: check_field_name(),
 *      input.c: resolve_json_value(), input.c: resolve_text_value()
 */
static const status_info_t *lookup(librefish_error_status_t st)
{
    if ((int)st < 0 || st >= LIBREFISH_STATUS_COUNT) return NULL;
    if (status_table[st].message == NULL) return NULL;
    return &status_table[st];
}

const char *librefish_error_message(librefish_error_status_t st)
{
    const status_info_t *info = lookup(st);
    return info != NULL ? info->message : "unknown";
}

const char *librefish_error_name(librefish_error_status_t st)
{
    const status_info_t *info = lookup(st);
    return info != NULL ? info->name : "unknown";
}

int librefish_error_exit_code_for(librefish_error_status_t st)
{
    const status_info_t *info = lookup(st);
    return info != NULL ? info->exit_code : 1;
}

librefish_error_status_t librefish_error_from_errno(int err)
{
    switch (err) {
    case ENOENT: /* No such file or directory */
        return LIBREFISH_ERROR_FILE_NOT_FOUND;
    case ENOTDIR: /* Part of the path is not a directory */
        return LIBREFISH_ERROR_FILE_NOT_FOUND;
    case EACCES:
        return LIBREFISH_ERROR_PERMISSION;
    case EPERM:
        return LIBREFISH_ERROR_PERMISSION;
    case EROFS: /* Read-only filesystem */
        return LIBREFISH_ERROR_PERMISSION;
    case ENOMEM: /* No memory */
        return LIBREFISH_ERROR_NO_MEMORY;
    case EFBIG: /* Set by util.c for files over the LIBREFISH_FILE_MAX */
        return LIBREFISH_ERROR_TOO_LARGE;
    case EINVAL:
        return LIBREFISH_ERROR_INVALID_VALUE;
    default:
        return LIBREFISH_ERROR_FILE_IO;
    }
}

/* -------- Reporting and recording only -------- */

/* Record everything that went wrong in the run, and all the functions below
 * should route through this internal structure */
/**
 * @brief The first error of the run: what librefish_error_finish() turns
 *        into the exit code and the JSON error object. Every reporting
 *        function below goes through it.
 */
static struct {
    bool recorded;
    librefish_error_status_t status;
    char message[1024];
    char hint[512];
    char source[256]; /* file the error came from, or "" when unknown */
} last_error = {false, LIBREFISH_OK, "", "", ""};

void librefish_error(librefish_error_status_t st, const char *fmt, ...)
{
    char message[sizeof(last_error.message)];
    va_list args;
    va_start(args, fmt);
    vsnprintf(message, sizeof(message), fmt, args);
    va_end(args);

    printty_debug("recorded error: %s (exit %i)\n", librefish_error_name(st),
                  librefish_error_exit_code_for(st));

    /* Safely print messages, relying on printty() to strip control
     * characters and other invalid terminal characters that could break
     * the terminal, so that the database cannot move the cursor or modify
     * colors, etc. */
    if (!output_json_mode()) {
        sanitty_opts_t opts = STYLE.error;
        opts.stream = stderr;
        printty("%s %s\n", opts, style_glyph(STYLE.fail, stderr), message);
    }

    if (last_error.recorded) return;

    last_error.recorded = true;
    last_error.status = st;
    snprintf(last_error.message, sizeof(last_error.message), "%s", message);
    last_error.hint[0] = '\0';
}

void librefish_error_hint(const char *fmt, ...)
{
    char hint[sizeof(last_error.hint)];
    va_list args;
    va_start(args, fmt);
    vsnprintf(hint, sizeof(hint), fmt, args);
    va_end(args);

    /* Do not show hints in JSON output mode, this would break the API layer */
    if (!output_json_mode()) {
        style_hint("%s\n", hint);
        return;
    }

    if (last_error.hint[0] == '\0') {
        snprintf(last_error.hint, sizeof(last_error.hint), "%s", hint);
    }
}

void librefish_error_source(const char *path)
{
    /* Only the first error is reported, so only its file is kept */
    if (!last_error.recorded || last_error.source[0] != '\0') return;
    snprintf(last_error.source, sizeof(last_error.source), "%s", path);
}

/**
 * @brief Prints the recorded error as the one JSON document of the run:
 *        {"error": {"code", "exit_code", "message", ["source"]}}.
 * @par Callers
 *      error.c: librefish_error_finish()
 */
static void print_error_json(void)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *error = cJSON_AddObjectToObject(root, "error");

    cJSON_AddStringToObject(error, "code",
                            librefish_error_name(last_error.status));
    cJSON_AddNumberToObject(error, "exit_code",
                            librefish_error_exit_code_for(last_error.status));
    cJSON_AddStringToObject(error, "message", last_error.message);

    if (last_error.source[0] != '\0') {
        cJSON_AddStringToObject(error, "source", last_error.source);
    }

    output_json(root);
    cJSON_Delete(root);
}

int librefish_error_finish(int command_rc)
{
    if (command_rc == EXIT_SUCCESS) return EXIT_SUCCESS;

    /* Here, a command has failed without reporting why so we consider it
     * a bug and JSON mode carries a custom message for the incident */
    if (!last_error.recorded && command_rc == EXIT_FAILURE &&
        output_json_mode()) {
        librefish_error(
            LIBREFISH_ERROR_INTERNAL,
            "command failed without reporting a reason or status information");
    }

    if (!last_error.recorded) return command_rc;

    if (output_json_mode()) print_error_json();
    return librefish_error_exit_code_for(last_error.status);
}
