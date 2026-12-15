/**
 * @file view.c
 * @brief '\<table\> view \<id | name\>': shows one entry of any table.
 *
 * Text output is for reading; with --json it prints the same data as
 * JSON. A shared entry (rod, lure ...) also lists the fish that use it.
 */

#include "commands.h"

int librefish_command_view(const librefish_entity_t *table, int argc,
                           const char **argv, const char *db_path, bool force)
{
    (void)force;

    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;
    int include_image_flag = 0;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_BOOLEAN('I', "include-images", &include_image_flag,
                    HELP_OPT_INCLUDE_IMAGES, NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "view", table);

    char epilog[256];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s view 3\n"
             "  " PROGRAM_NAME
             " --json --include-null %s view 52 --include-images\n",
             noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);

    if (!librefish_common_one_target(&argparse, remaining, argv, noun)) {
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    cJSON *entry = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    int id = librefish_common_resolve_target(db, table, argv[0]);
    if (id < 0) goto cleanup;

    bool skip_null = !output_include_null();
    bool include_image = (include_image_flag == 1);

    if (is_fish) {
        entry = librefish_db_get_fish(db, id, skip_null, include_image);
        if (entry == NULL) {
            librefish_common_db_error(db, "failed to read fish: %i", id);
            goto cleanup;
        }

        if (output_json_mode())
            output_json(entry);
        else
            output_fish_detail(entry);

        rc = EXIT_SUCCESS;
        goto cleanup;
    }

    entry = librefish_db_entity_get(db, table, id, skip_null, include_image);
    if (entry == NULL) {
        librefish_common_db_error(db, "failed to read %s: %i", noun, id);
        goto cleanup;
    }

    /* A shared entry also shows the fish that use it */
    cJSON *users = librefish_db_entity_fish(db, table, id);
    if (users == NULL) {
        librefish_common_db_error(db, "failed to read the fish of %s: %i", noun,
                                  id);
        goto cleanup;
    }

    if (cJSON_GetArraySize(users) > 0 || !skip_null) {
        cJSON_AddItemToObject(entry, "fish", users);
    } else {
        cJSON_Delete(users);
    }

    if (output_json_mode()) {
        cJSON_AddNumberToObject(entry, "id", id);
        output_json(entry);
    } else {
        char heading[64];
        snprintf(heading, sizeof(heading), "%s %i", noun, id);
        output_entity_detail(entry, heading);
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_Delete(entry);
    return rc;
}
