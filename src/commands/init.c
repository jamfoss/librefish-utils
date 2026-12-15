/**
 * @file init.c
 * @brief 'librefish init': creates a new database with the LibreFish
 *        schema, replacing an existing file only after asking (or with
 *        --force), in one transaction.
 */

#include <errno.h>
#include "commands.h"

/* Create or overwrite a database file with the standard schema. Built-in
 * checking to prevent accidental or potential overwriting of the existing
 * database, since it is highly uncommon usage to overwrite the existing
 * public database. */
int librefish_command_init(int argc, const char **argv, const char *db_path,
                           bool force)
{
    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_command(&help, "init");

    static const char *const epilog =
        "\nExamples:\n"
        "  " PROGRAM_NAME " --path ./fish.db init\n"
        "  " PROGRAM_NAME " --json -p /mnt/librefish/fish.db init\n";

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        librefish_error_hint(
            "use the -p | --path flag to specify a path and name for "
            "the new database file");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    /* Cleanup block initializations */
    int rc = EXIT_FAILURE;
    sqlite3 *db = NULL;
    bool in_transaction = false;

    if (librefish_db_file_exists(db_path)) {
        db = librefish_common_open_db(db_path, LIBREFISH_OPEN_ANY);
        if (db == NULL) return EXIT_FAILURE;

        table_check_result_t check = librefish_db_schema_check_status(db);
        librefish_db_close(db);

        bool has_data =
            (check == TABLES_PRESENT || check == TABLES_CHECK_FAILED);
        if (has_data) {
            const char *prompt =
                "A database already exists that contains data. Overwrite it?";
            if (!librefish_common_confirm(prompt, force)) return EXIT_FAILURE;

            if (remove(db_path) != 0) {
                int saved_errno = errno;
                librefish_common_file_error(
                    saved_errno, "cannot remove existing database file: %s",
                    db_path);
                return EXIT_FAILURE;
            }
        }
    }

    /* Begin processing */
    db = librefish_common_open_db(db_path, LIBREFISH_OPEN_CREATE);
    if (db == NULL) return EXIT_FAILURE;

    if (!librefish_db_begin(db)) {
        librefish_common_db_error(db, "failed to start an SQLite transaction");
        goto cleanup;
    }

    in_transaction = true;

    if (!librefish_db_schema_init(db)) {
        librefish_common_db_error(db, "failed to create the database tables");
        goto cleanup;
    }

    if (!librefish_db_commit(db)) {
        librefish_common_db_error(db, "failed to save the new database");
        goto cleanup;
    }

    in_transaction = false;

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "initialized");
        cJSON_AddStringToObject(result, "database", db_path);
        output_json(result);
        cJSON_Delete(result);
    } else {
        printty("%s initialized database: %s\n", STYLE.success,
                style_glyph(STYLE.ok, stdout), db_path);
    }

    rc = EXIT_SUCCESS;

cleanup:
    if (in_transaction) librefish_db_rollback(db);
    librefish_db_close(db);
    return rc;
}
