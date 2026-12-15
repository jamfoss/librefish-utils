/**
 * @file help.c
 * @brief The help that is not one command's own -h: --help-more (the
 *        database's tables and fields, and the words of the word-list
 *        fields), and each table's help page ('librefish rod -h').
 */

#include "commands.h"

/* 'librefish --help-more [OPTION]': the allowed words of the fields
 * that take a word list, with what each word means. Needs no database. */
int librefish_command_help(const char *db_path, const char *mode)
{
    if (mode == NULL) return EXIT_FAILURE;

    int rc = EXIT_FAILURE;

    /* Anything else, assume that the user wanted to search for something,
     * and searches exit earlier than any other option. This doesn't
     * require a database connection, so we check before opening a handle. */
    if (strcmp(mode, "tables") != 0 && strcmp(mode, "fields") != 0 &&
        strcmp(mode, "all") != 0) {
        cJSON *words = librefish_words_to_json(mode);
        if (words == NULL) {
            librefish_error(LIBREFISH_ERROR_NOT_FOUND,
                            "field '%s' has no word list", mode);
            librefish_error_hint(
                "'" PROGRAM_NAME
                " --help-more fields' lists the fields that have one");
            cJSON_Delete(words);
            return rc;
        }

        if (output_json_mode())
            output_json(words);
        else
            output_words(words);

        cJSON_Delete(words);
        rc = EXIT_SUCCESS;
        return rc;
    }

    /* Database only needs to be opened for the fields and tables calls */
    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) return EXIT_FAILURE;

    cJSON *root = cJSON_CreateObject();
    cJSON *tables = NULL;
    cJSON *fields = NULL;
    cJSON *words = NULL;

    if (root == NULL) goto cleanup;

    /* Display only tables help panel */
    if (strcmp(mode, "tables") == 0 || strcmp(mode, "all") == 0) {
        tables = librefish_db_list_tables(db);
        if (tables == NULL) {
            librefish_common_db_error(db, "failed to list the database tables");
            goto cleanup;
        }
    }

    /* Display all fields and field input definitions */
    if (strcmp(mode, "fields") == 0 || strcmp(mode, "all") == 0) {
        fields = librefish_db_list_fields(db);
        if (fields == NULL) {
            librefish_common_db_error(db, "failed to list the database fields");
            goto cleanup;
        }

        words = librefish_words_to_json(NULL);
        if (words == NULL) {
            librefish_error(LIBREFISH_ERROR_NOT_FOUND,
                            "failed to return field word list");
            goto cleanup;
        }
    }

    if (output_json_mode()) {
        if (tables != NULL) {
            cJSON_AddItemToObject(root, "tables", tables);
            tables = NULL;
        }

        if (fields != NULL) {
            cJSON_AddItemToObject(root, "fields", fields);
            cJSON_AddItemToObject(root, "field_words", words);
            fields = NULL;
            words = NULL;
        }

        output_json(root);
    } else {
        if (tables != NULL) {
            printty("Tables:\n", STYLE.heading);
            output_tables(tables);
            printty("\n", (sanitty_opts_t){0});
        }

        if (fields != NULL) {
            printty("Fields:\n", STYLE.heading);
            output_fields(fields);
            printty("\n", (sanitty_opts_t){0});
            output_words(words);
        }
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_Delete(tables);
    cJSON_Delete(fields);
    cJSON_Delete(words);
    cJSON_Delete(root);
    return rc;
}
