/**
 * @file template.c
 * @brief '\<table\> template': an empty entry of any table, to fill in.
 *
 * Prints it, writes it to a file (--output), or opens it in an editor
 * (--edit). Every table gets all three; only building the template
 * differs: fish reads its columns from the database (db.c), the shared
 * tables build theirs from their description (db_entity.c), no database
 * needed.
 */

#include <errno.h>
#include "commands.h"

int librefish_command_template(const librefish_entity_t *table, int argc,
                               const char **argv, const char *db_path,
                               bool force)
{
    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;

    const char *output_path = NULL;
    const char *editor_override = NULL;
    int edit_flag = 0;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('o', "output", &output_path, HELP_OPT_OUTPUT, NULL, 0, 0),
        OPT_BOOLEAN('E', "edit", &edit_flag, HELP_OPT_EDIT, NULL, 0, 0),
        OPT_STRING('e', "editor", &editor_override, HELP_OPT_EDITOR, NULL, 0,
                   0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "template", table);

    char epilog[512];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s template\n"
             "  " PROGRAM_NAME " %s template --edit\n"
             "  " PROGRAM_NAME " %s template --editor vim --edit\n"
             "  " PROGRAM_NAME " %s template --edit -o /mnt/%s.json\n",
             noun, noun, noun, noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    /* Cleanup block initializations */
    int rc = EXIT_FAILURE;
    sqlite3 *db = NULL;
    cJSON *template_json = NULL;
    char *json_str = NULL;
    char path[512] = "";
    const char *editor = NULL;

    if (edit_flag) {
        editor = (editor_override != NULL && editor_override[0] != '\0')
                     ? editor_override
                     : getenv("EDITOR");

        if (editor == NULL || editor[0] == '\0') {
            librefish_error(LIBREFISH_ERROR_USAGE, "no editor available");
            librefish_error_hint(
                "specify one with the --editor option flag, or set the "
                "$EDITOR environment variable");
            return EXIT_FAILURE;
        }
    }

    if (is_fish) {
        db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
        if (db == NULL) goto cleanup;

        template_json = librefish_db_build_template_json(db);
        if (template_json == NULL) {
            librefish_common_db_error(db, "failed to build the template");
            goto cleanup;
        }
    } else {
        template_json = librefish_db_entity_template(table);
        if (template_json == NULL) {
            librefish_error(LIBREFISH_ERROR_NO_MEMORY,
                            "failed to build the %s template", noun);
            goto cleanup;
        }
    }

    json_str = cJSON_Print(template_json);
    if (json_str == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY,
                        "failed to build the %s entry template", noun);
        goto cleanup;
    }

    /* No file and no editor only prints the template to stdout */
    if (output_path == NULL && !edit_flag) {
        printf("%s\n", json_str);
        rc = EXIT_SUCCESS;
        goto cleanup;
    }

    if (output_path != NULL) {
        if (!librefish_common_confirm_overwrite_file(output_path, force))
            goto cleanup;
        int n = snprintf(path, sizeof(path), "%s", output_path);
        if (n < 0 || (size_t)n >= sizeof(path)) {
            librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                            "output path is too long (max %zu characters)",
                            sizeof(path) - 1);
            goto cleanup;
        }
    } else if (!librefish_util_get_temp_file_path(path, sizeof(path), false) &&
               !librefish_util_get_temp_file_path(path, sizeof(path), true)) {
        librefish_error(LIBREFISH_ERROR_INTERNAL,
                        "no available file path for template creation");
        goto cleanup;
    }

    if (!librefish_util_write_string_to_file(path, json_str)) {
        librefish_error(LIBREFISH_ERROR_INTERNAL,
                        "cannot write the template to file: %s", path);
        goto cleanup;
    }

    if (edit_flag) {
        if (!librefish_util_launch_editor(editor, path)) {
            librefish_error(LIBREFISH_ERROR_EDITOR,
                            "editor '%s' exited with errors or was not found",
                            editor);
            librefish_error_hint("template is saved at %s", path);
            goto cleanup;
        }
    }

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "written");
        cJSON_AddStringToObject(result, "path", path);
        output_json(result);
        cJSON_Delete(result);
    } else if (edit_flag) {
        printty("%s generated template: ", STYLE.success,
                style_glyph(STYLE.ok, stdout));
        printty("%s\n",
                (sanitty_opts_t){.style = SANITTY_STYLE_BOLD,
                                 .color_scope = SANITTY_SCOPE_TEXT,
                                 .fg_color_256 =
                                     LIBREFISH_PALETTE_DEFAULT_BROWN_256,
                                 .fg_color = LIBREFISH_PALETTE_DEFAULT_BROWN},
                path);
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_free(json_str);
    cJSON_Delete(template_json);
    return rc;
}
