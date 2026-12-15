/**
 * @file error.h
 * @brief Error reporting for the whole program: one status per kind of
 *        failure, each with a fixed exit code, a stable name for JSON output
 *        and a default message.
 *
 * A command reports a failure with librefish_error() (and, optionally,
 * librefish_error_hint()), then returns EXIT_FAILURE. main() passes that
 * return code to librefish_error_finish(), which turns the FIRST recorded
 * error into the process exit code and, in JSON mode, prints the single
 * JSON error object. Only the first error of a run is recorded; later ones
 * are still printed (in text mode) but do not change the result.
 *
 * Exit codes: 0 success, 1 runtime failure (database, file, memory, editor,
 * internal), 2 usage error, 3 not found, 4 invalid or too large input,
 * 5 duplicate.
 */

#ifndef LIBREFISH_ERROR_H
#define LIBREFISH_ERROR_H

#include "../vendor/sanitty.h" /* SANITTY_PRINTF_FMT */

/**
 * @brief Every kind of failure the program reports.
 *
 * The order is part of the table in error.c (each value indexes its own
 * row); add new values before LIBREFISH_STATUS_COUNT and give each a row.
 */
typedef enum {
    LIBREFISH_OK = 0, /**< success (exit 0) */
    LIBREFISH_ERROR_USAGE, /**< bad command line (exit 2) */
    LIBREFISH_ERROR_INVALID_VALUE, /**< a value breaks a rule (exit 4) */
    LIBREFISH_ERROR_TOO_LARGE, /**< input over a size limit (exit 4) */
    LIBREFISH_ERROR_NOT_FOUND, /**< no such entry (exit 3) */
    LIBREFISH_ERROR_DUPLICATE, /**< the name already exists (exit 5) */
    LIBREFISH_ERROR_DATABASE, /**< SQLite reported an error (exit 1) */
    LIBREFISH_ERROR_FILE_NOT_FOUND, /**< a path does not exist (exit 1) */
    LIBREFISH_ERROR_PERMISSION, /**< no permission, read-only (exit 1) */
    LIBREFISH_ERROR_FILE_IO, /**< reading or writing failed (exit 1) */
    LIBREFISH_ERROR_NO_MEMORY, /**< an allocation failed (exit 1) */
    LIBREFISH_ERROR_EDITOR, /**< the text editor failed (exit 1) */
    LIBREFISH_ERROR_INTERNAL, /**< a bug in the program (exit 1) */
    LIBREFISH_STATUS_COUNT /**< the number of statuses (not one) */
} librefish_error_status_t;

/**
 * @brief The default message of a status, e.g. "not found".
 * @param st Any status; out-of-range values are allowed.
 * @return A static string; "unknown" for an out-of-range status.
 * @par Callers
 *      common.c: librefish_common_db_error(),
 *      common.c: librefish_common_file_error()
 */
const char *librefish_error_message(librefish_error_status_t st);

/**
 * @brief The stable name of a status, e.g. "not_found": the "code" member
 *        of the JSON error object.
 * @param st Any status; out-of-range values are allowed.
 * @return A static string; "unknown" for an out-of-range status.
 * @par Callers
 *      error.c: librefish_error(), error.c: print_error_json()
 */
const char *librefish_error_name(librefish_error_status_t st);

/**
 * @brief The process exit code of a status.
 * @param st Any status; out-of-range values are allowed.
 * @return 0 to 5 (see the file comment); 1 for an out-of-range status.
 * @par Callers
 *      error.c: librefish_error(), error.c: librefish_error_finish(),
 *      error.c: print_error_json(), search.c: match_exit_code()
 */
int librefish_error_exit_code_for(librefish_error_status_t st);

/**
 * @brief Maps a C errno value to the closest status.
 * @param err An errno value saved right after the failing call.
 * @return FILE_NOT_FOUND (ENOENT, ENOTDIR), PERMISSION (EACCES, EPERM,
 *         EROFS), NO_MEMORY (ENOMEM), TOO_LARGE (EFBIG, which util.c sets
 *         for files over LIBREFISH_FILE_MAX), INVALID_VALUE (EINVAL), or
 *         FILE_IO for anything else.
 * @par Callers
 *      common.c: librefish_common_file_error()
 */
librefish_error_status_t librefish_error_from_errno(int err);

/* Reporting only */
/**
 * @brief Reports an error: prints it to stderr in text mode, and records it
 *        when it is the first error of the run.
 *
 * The message goes through printty(), which removes terminal control
 * characters, so text that came from the database or a file cannot move
 * the cursor or change colors. Nothing is printed in JSON mode: the error
 * is printed once, as JSON, by librefish_error_finish().
 *
 * @param st  The status; decides the exit code and the JSON "code".
 * @param fmt A printf format, then its arguments. The message is cut at
 *            1023 bytes.
 * @par Callers
 *      61 functions in 18 files: add.c, check.c, common.c, dispatch.c,
 *      error.c, export.c, help_more.c, images.c, import.c, init.c, input.c,
 *      list.c, main.c, meta.c, modify.c, search.c, template.c, words.c
 */
void librefish_error(librefish_error_status_t st, const char *fmt, ...)
    SANITTY_PRINTF_FMT(2, 3);

/**
 * @brief Adds a hint to the error just reported: what the user can do.
 *
 * Printed to stderr in text mode. In JSON mode it is not printed; the
 * first hint is stored with the recorded error, but the JSON error object
 * does not include it (yet).
 *
 * @param fmt A printf format, then its arguments. The hint is cut at 511
 *            bytes.
 * @par Callers
 *      46 functions in 16 files: add.c, check.c, common.c, dispatch.c,
 *      export.c, help_more.c, images.c, import.c, init.c, input.c, list.c,
 *      main.c, modify.c, search.c, template.c, words.c
 */
void librefish_error_hint(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);

/**
 * @brief Names the file the recorded error came from (the JSON "source"
 *        member), e.g. the file an import was reading.
 *
 * Does nothing when no error is recorded yet, or when a source is already
 * set: only the first error's file is kept.
 *
 * @param path The file's path; cut at 255 bytes.
 * @par Callers
 *      import.c: collect_items(), import.c: run_import(),
 *      import.c: run_items(), modify.c: librefish_command_modify()
 */
void librefish_error_source(const char *path);

/**
 * @brief Turns a command's return code into the process exit code, and in
 *        JSON mode prints the one JSON error object.
 *
 * A command that failed without reporting anything is a bug: in JSON mode
 * it gets an INTERNAL error, so the output is still one valid JSON
 * document.
 *
 * @param command_rc What the command returned (EXIT_SUCCESS, EXIT_FAILURE,
 *                   or an exit code of its own).
 * @return EXIT_SUCCESS, the recorded error's exit code, or @p command_rc
 *         when nothing was recorded (text mode).
 * @par Callers
 *      main.c: main()
 */
int librefish_error_finish(int command_rc);

#endif
