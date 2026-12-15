/**
 * @file export.c
 * @brief '\<table\> export \<id | name\>' (one entry of any table; a fish can
 *        bring its gear along as a bundle) and 'librefish export' (the
 *        whole database as one bundle).
 *
 * Both build a JSON document, then hand it to write_export(), which prints
 * it or writes it to --output.
 */

#include <errno.h>
#include "commands.h"

/**
 * @brief The shared end of both exports: prints the JSON, or writes it to
 *        @p output_path (asking before replacing a regular file), then
 *        reports in JSON mode.
 * @param results     The JSON to export.
 * @param output_path The --output file, or NULL for stdout.
 * @param force       true to replace a file without asking.
 * @param what        "rod 2", "the database" ..., for messages.
 * @param noun        The JSON report's "type", or NULL to leave it out.
 * @param id          The JSON report's "id", or < 0 to leave it out.
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      export.c: librefish_command_export(),
 *      export.c: librefish_command_export_all()
 */
static int write_export(const cJSON *results, const char *output_path,
                        bool force, const char *what, const char *noun, int id)
{
    if (output_path == NULL) {
        /* Exports are always in JSON format, 'view' is the stdout equivalent */
        output_json(results);
        return EXIT_SUCCESS;
    }

    if (!librefish_common_confirm_overwrite_file(output_path, force)) {
        return EXIT_FAILURE;
    }

    char *text = cJSON_Print(results);
    if (text == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY, "failed to export %s", what);
        return EXIT_FAILURE;
    }

    /* Errno must be saved before cJSON frees / alters memory */
    bool written = librefish_util_write_string_to_file(output_path, text);
    int saved_errno = errno;
    cJSON_free(text);

    if (!written) {
        librefish_common_file_error(saved_errno, "cannot write data to %s",
                                    output_path);
        return EXIT_FAILURE;
    }

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "exported");
        if (noun != NULL) cJSON_AddStringToObject(result, "type", noun);
        if (id >= 0) cJSON_AddNumberToObject(result, "id", id);
        cJSON_AddStringToObject(result, "path", output_path);

        output_json(result);
        cJSON_Delete(result);
    }

    return EXIT_SUCCESS;
}

/**
 * @brief Warns, in text mode, that an export without images carries none.
 * @par Callers
 *      export.c: librefish_command_export(),
 *      export.c: librefish_command_export_all()
 */
static void warn_no_images(void)
{
    if (!output_json_mode()) {
        style_warning("images are not included - importing this file carries "
                      "no images\n");
    }
}

int librefish_command_export(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path, bool force)
{
    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;
    const char *output_path = NULL;
    int no_images_flag = 0;
    int with_links_flag = 0;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('o', "output", &output_path, HELP_OPT_OUTPUT, NULL, 0, 0),
        OPT_BOOLEAN(0, "no-images", &no_images_flag, HELP_OPT_NO_IMAGES, NULL,
                    0, 0),
        OPT_BOOLEAN('L', "with-links", &with_links_flag, HELP_OPT_WITH_LINKS,
                    NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "export", table);

    char epilog[256];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s export 3\n"
             "  " PROGRAM_NAME " %s export 3 -o %s_3.json --no-images\n",
             noun, noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);

    if (!librefish_common_one_target(&argparse, remaining, argv, noun)) {
        return EXIT_FAILURE;
    }

    if (with_links_flag && !is_fish) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "option flag --with-links can only be used with the "
                        "'fish' subcommand");
        librefish_error_hint("use the command '" PROGRAM_NAME
                             " %s view' to list fish that use this %s",
                             noun, noun);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    cJSON *results = NULL;
    bool include_image = (no_images_flag == 0);

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    int id = librefish_common_resolve_target(db, table, argv[0]);
    if (id < 0) goto cleanup;

    if (is_fish && with_links_flag) {
        results = librefish_common_build_bundle(db, id, include_image);
    } else if (is_fish) {
        results = librefish_db_get_fish(db, id, true, include_image);
    } else {
        results = librefish_db_entity_get(db, table, id, true, include_image);
    }

    if (results == NULL) {
        librefish_common_db_error(db, "failed to read %s: %i", noun, id);
        goto cleanup;
    }

    if (!include_image) {
        if (!(is_fish && with_links_flag)) {
            librefish_common_drop_images(results);
            warn_no_images();
        }
    }

    char what[160];
    snprintf(what, sizeof(what), "%s %i", noun, id);
    rc = write_export(results, output_path, force, what, is_fish ? NULL : noun,
                      id);

cleanup:
    librefish_db_close(db);
    cJSON_Delete(results);
    return rc;
}

int librefish_command_export_all(int argc, const char **argv,
                                 const char *db_path, bool force)
{
    const char *output_path = NULL;
    int no_images_flag = 0;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('o', "output", &output_path, HELP_OPT_OUTPUT, NULL, 0, 0),
        OPT_BOOLEAN(0, "no-images", &no_images_flag, HELP_OPT_NO_IMAGES, NULL,
                    0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_command(&help, "export");

    static const char *const epilog =
        "\nExamples:\n"
        "  " PROGRAM_NAME " export -o fishdb.json\n"
        "  " PROGRAM_NAME " export -o fishdb.json --no-images\n";

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        librefish_error_hint(
            "'" PROGRAM_NAME
            " export' writes the entire database to a JSON bundle file - "
            "export a single entry using the command '" PROGRAM_NAME
            " <entity> export <id | unique_name>'");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    cJSON *results = NULL;
    bool include_image = (no_images_flag == 0);

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    /* -1 represents no single fish, meaning export entire database */
    results = librefish_common_build_bundle(db, -1, include_image);
    if (results == NULL) {
        librefish_common_db_error(db, "failed to read the database");
        goto cleanup;
    }

    if (!include_image) warn_no_images();

    rc = write_export(results, output_path, force, "the database", NULL, -1);

cleanup:
    librefish_db_close(db);
    cJSON_Delete(results);
    return rc;
}
