/**
 * @file modify.c
 * @brief '\<table\> modify \<id | name\>': changes one entry of any table, in a
 *        text editor (the entry as it is now) or --from a JSON file.
 *
 * A field that is given is set, null clears it, a field left out is not
 * changed, and a given list replaces the old one. A shared entry is changed
 * once, and every fish linked to it sees the change.
 */
#include "commands.h"

int librefish_command_modify(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path, bool force)
{

    bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;
    const char *editor = NULL;
    const char *from_path = NULL;
    int include_image_flag = 0;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('e', "editor", &editor, HELP_OPT_EDITOR, NULL, 0, 0),
        OPT_STRING('m', "from", &from_path, HELP_OPT_FROM, NULL, 0, 0),
        OPT_BOOLEAN('I', "include-images", &include_image_flag,
                    HELP_OPT_INCLUDE_IMAGES, NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "modify", table);

    char epilog[256];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s modify 3\n"
             "  " PROGRAM_NAME " %s modify 4 --editor nano\n"
             "  " PROGRAM_NAME " %s modify 5 --from fish_updates.json\n"
             "  " PROGRAM_NAME " %s modify 6 --from -\n"
             "  EDITOR=vim " PROGRAM_NAME " %s modify 7\n",
             noun, noun, noun, noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);

    if (!librefish_common_one_target(&argparse, remaining, argv, noun)) {
        return EXIT_FAILURE;
    }

    if (editor != NULL && from_path != NULL) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "invalid flag combination specified");
        librefish_error_hint(
            "option flag --editor cannot be combined with --from");
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    int id = -1;
    bool unchanged = false;
    char temp_path[1024] = "";
    cJSON *current = NULL;
    cJSON *root = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_WRITE);
    if (db == NULL) goto cleanup;

    id = librefish_common_resolve_target(db, table, argv[0]);
    if (id < 0) goto cleanup;

    bool include_image = (include_image_flag == 1);
    current =
        is_fish ? librefish_db_get_fish(db, id, false, include_image)
                : librefish_db_entity_get(db, table, id, false, include_image);
    if (current == NULL) {
        librefish_common_db_error(db, "failed to read %s: %i", noun, id);
        goto cleanup;
    }

    root = librefish_common_read_input(from_path, editor, current, &unchanged,
                                       temp_path, sizeof(temp_path));
    if (unchanged) {
        remove(temp_path);
        temp_path[0] = '\0';
        librefish_common_report_unchanged();
        rc = EXIT_SUCCESS;
        goto cleanup;
    }

    if (root == NULL) goto cleanup;

    if (from_path == NULL) {
        librefish_common_drop_unchanged_images(current, root);

        if (librefish_common_raw_image_edited(current, root) &&
            !librefish_common_confirm(
                "raw base64 image data was modified in the file, save it?",
                force)) {
            goto cleanup;
        }
    }

    bool ok = is_fish ? librefish_input_update_fish_json(db, root, id)
                      : librefish_input_update_entity_json(db, table, root, id);
    if (!ok) {
        if (from_path != NULL) librefish_error_source(from_path);
        goto cleanup;
    }

    if (temp_path[0] != '\0') {
        remove(temp_path);
        temp_path[0] = '\0';
    }

    if (is_fish && from_path != NULL) {
        librefish_common_report_written_from_file("updated", id, from_path);
    } else {
        librefish_common_report_target_written(table, "updated", id);
    }

    rc = EXIT_SUCCESS;

cleanup:
    if (rc != EXIT_SUCCESS && temp_path[0] != '\0') {
        librefish_error_hint("edits remain accessible at path %s and can "
                             "be applied using '" PROGRAM_NAME
                             " %s modify %i --from %s'",
                             temp_path, noun, id, temp_path);
    }

    librefish_db_close(db);
    cJSON_Delete(root);
    cJSON_Delete(current);
    return rc;
}
