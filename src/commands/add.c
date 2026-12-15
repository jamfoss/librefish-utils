/**
 * @file add.c
 * @brief '\<table\> add': a new entry of any table, written in a text editor
 *        from an empty template.
 *
 * The usual command line pattern: write the template to a temporary file,
 * open the editor on it, wait for it to close, read the file back. Adding
 * from a file someone already has is '\<table\> import'.
 *
 * The saved entry goes through the import code, by its name (a fish by its
 * scientific name): a name that exists with the same data is skipped, with
 * other data it is overwritten only when confirmed.
 */

#include "commands.h"

int librefish_command_add(const librefish_entity_t *table, int argc,
                          const char **argv, const char *db_path, bool force)
{
    bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;
    const char *editor = NULL;

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('e', "editor", &editor, HELP_OPT_EDITOR, NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "add", table);

    char epilog[256];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s add\n"
             "  " PROGRAM_NAME " %s add --editor nano\n"
             "  EDITOR=vim " PROGRAM_NAME " %s add\n",
             noun, noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected arguments provided: %s", argv[0]);
        librefish_error_hint(
            "add automatically opens an empty data template file in the "
            "default text editor, use '" PROGRAM_NAME
            " %s import [FILE]' to add data from a file",
            noun);
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    bool unchanged = false;
    char temp_path[1024] = "";
    cJSON *template_json = NULL;
    cJSON *root = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_WRITE);
    if (db == NULL) goto cleanup;

    template_json = is_fish ? librefish_db_build_template_json(db)
                            : librefish_db_entity_template(table);
    if (template_json == NULL) {
        librefish_common_db_error(db, "failed to build %s data template", noun);
        goto cleanup;
    }

    root = librefish_common_read_input(NULL, editor, template_json, &unchanged,
                                       temp_path, sizeof(temp_path));
    if (unchanged) {
        remove(temp_path);
        temp_path[0] = '\0';
        librefish_common_report_unchanged();
        rc = EXIT_SUCCESS;
        goto cleanup;
    }

    if (root == NULL) goto cleanup;

    /* One item goes through import code, item.e is the table and NULL means
     * fish too, so 'table' is passed as-is */
    librefish_import_item_t item;
    memset(&item, 0, sizeof(item));
    item.e = table;
    item.json = root;
    item.outcome = LIBREFISH_IMPORT_UNCHANGED;
    if (!librefish_import_items(db, &item, 1, force, false)) goto cleanup;

    remove(temp_path);
    temp_path[0] = '\0';
    librefish_common_report_target_written(
        table, librefish_import_outcome_word(item.outcome), item.id);
    rc = EXIT_SUCCESS;

cleanup:
    if (rc != EXIT_SUCCESS && temp_path[0] != '\0') {
        librefish_error_hint("edits remain accessible at path %s and can "
                             "be imported using '" PROGRAM_NAME
                             " %s import %s'",
                             temp_path, noun, temp_path);
    }

    librefish_db_close(db);
    cJSON_Delete(root);
    cJSON_Delete(template_json);
    return rc;
}
