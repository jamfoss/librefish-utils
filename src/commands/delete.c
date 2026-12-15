/**
 * @file delete.c
 * @brief '\<table\> delete \<id | name\>': deletes one entry of any table.
 *
 * The steps are the same for every table: parse, open, find the entry,
 * show it and ask, delete, report. Only four of them differ for fish,
 * because fish still has its own database functions (db.c) while the
 * shared tables use the generic ones (db_entity.c). Those four are the
 * 'if (is_fish)' branches below.
 */

#include "commands.h"

int librefish_command_delete(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path, bool force)
{
    /* NULL is fish, name it once, so the branches below read clearly */
    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "delete", table);

    char epilog[256];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s delete 3\n"
             "  " PROGRAM_NAME " --force %s delete 4\n",
             noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);

    if (!librefish_common_one_target(&argparse, remaining, argv, noun)) {
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    cJSON *preview = NULL;
    cJSON *users = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_WRITE);
    if (db == NULL) goto cleanup;

    int id = librefish_common_resolve_target(db, table, argv[0]);
    if (id < 0) goto cleanup;

    if (!force && !output_json_mode()) {
        if (is_fish) {
            preview = librefish_db_get_fish(db, id, false, false);
            if (preview == NULL) {
                librefish_common_db_error(db, "failed to read fish %i", id);
                goto cleanup;
            }

            output_fish_detail(preview);
            style_warning("all data shown above is about to be deleted\n");
        } else {
            preview = librefish_db_entity_get(db, table, id, true, false);
            users = librefish_db_entity_fish(db, table, id);
            if (preview == NULL || users == NULL) {
                librefish_common_db_error(db, "failed to read %s: %i", noun,
                                          id);
                goto cleanup;
            }

            char heading[64];
            snprintf(heading, sizeof(heading), "%s %i", noun, id);
            output_entity_detail(preview, heading);
            style_warning(
                "%s data shown above is about to be deleted, %d fish use it\n",
                noun, cJSON_GetArraySize(users));
        }
    }

    char prompt[128];
    if (is_fish) {
        snprintf(prompt, sizeof(prompt),
                 "are you sure you want to delete this entry?");
    } else {
        snprintf(prompt, sizeof(prompt),
                 "are you sure you want to delete this %s data?", noun);
    }

    if (!librefish_common_confirm(prompt, force)) goto cleanup;

    bool deleted = is_fish ? librefish_db_delete_fish(db, id)
                           : librefish_db_entity_delete(db, table, id);

    if (!deleted) {
        if (is_fish) {
            librefish_common_db_error(db, "failed to delete fish '%s' (%i)",
                                      argv[0], id);
        } else {
            librefish_common_db_error(db, "failed to delete %s: %i", noun, id);
        }

        goto cleanup;
    }

    librefish_common_report_target_written(table, "deleted", id);
    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_Delete(preview);
    cJSON_Delete(users);
    return rc;
}
