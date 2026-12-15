/**
 * @file check.c
 * @brief 'librefish check': checks the database file and lists what is
 *        worth a look. See db_check.c for what is checked.
 *
 * The exit code is 0 when the file is sound, 1 when SQLite finds damage or
 * a link points at a row that does not exist. Notes never change it.
 */

#include "commands.h"

/**
 * @brief Prints one list of notes, one line each: "  unused rod 'surf
 *        rod' (rod 3)".
 * @param rows     The rows (objects with "id" and the name).
 * @param what     What the list is, e.g. "unused rod".
 * @param noun     The table noun for "(rod 3)".
 * @param name_key The member holding the name ("name" or
 *                 "scientific_name").
 * @return The number of rows printed.
 * @par Callers
 *      check.c: librefish_command_check()
 */
static int print_notes(const cJSON *rows, const char *what, const char *noun,
                       const char *name_key)
{
    int count = 0;
    const cJSON *row = NULL;
    cJSON_ArrayForEach(row, rows)
    {
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(row, "id");
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(row, name_key);
        printty("  %-24s ", STYLE.label, what);
        printty("%s", STYLE.value,
                cJSON_IsString(name) ? name->valuestring : "");
        printty(" (%s %d)\n", STYLE.dim, noun,
                cJSON_IsNumber(id) ? id->valueint : 0);
        count++;
    }

    return count;
}

int librefish_command_check(int argc, const char **argv, const char *db_path)
{
    struct argparse_option options[] = {OPT_HELP(), OPT_END()};

    librefish_help_t help;
    librefish_help_prepare_command(&help, "check");

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description,
                      "\nExamples:\n  " PROGRAM_NAME " check\n  " PROGRAM_NAME
                      " --json check\n");
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) return EXIT_FAILURE;

    cJSON *report = librefish_db_check(db);
    if (report == NULL) {
        librefish_common_db_error(db, "failed to check the database");
        librefish_db_close(db);
        return EXIT_FAILURE;
    }

    librefish_db_close(db);

    int problems =
        cJSON_GetArraySize(
            cJSON_GetObjectItemCaseSensitive(report, "integrity_problems")) +
        cJSON_GetArraySize(
            cJSON_GetObjectItemCaseSensitive(report, "broken_links"));

    /* JSON mode keeps its rule of one document on stdout: the report when
     * the file is sound, the usual error object when it is damaged */
    if (output_json_mode()) {
        if (problems > 0) {
            cJSON_Delete(report);
            librefish_error(LIBREFISH_ERROR_DATABASE,
                            "database is damaged: %d problem(s) found",
                            problems);
            librefish_error_hint("'" PROGRAM_NAME
                                 " check' without --json lists them");
            return EXIT_FAILURE;
        }

        output_json(report);
        cJSON_Delete(report);
        return EXIT_SUCCESS;
    }

    printty("Database check: %s\n", STYLE.heading, db_path);

    const cJSON *integrity =
        cJSON_GetObjectItemCaseSensitive(report, "integrity_problems");
    const cJSON *links =
        cJSON_GetObjectItemCaseSensitive(report, "broken_links");
    printty("  %-24s ", STYLE.label, "file integrity");
    printty("%s\n", STYLE.value,
            cJSON_GetArraySize(integrity) == 0 ? "ok" : "DAMAGED");

    const cJSON *row = NULL;
    cJSON_ArrayForEach(row, integrity)
    {
        const cJSON *text =
            cJSON_GetObjectItemCaseSensitive(row, "integrity_check");
        printty("    %s\n", STYLE.value,
                cJSON_IsString(text) ? text->valuestring : "");
    }

    printty("  %-24s ", STYLE.label, "links between tables");
    printty("%s\n", STYLE.value,
            cJSON_GetArraySize(links) == 0 ? "ok" : "BROKEN");

    cJSON_ArrayForEach(row, links)
    {
        const cJSON *table = cJSON_GetObjectItemCaseSensitive(row, "table");
        const cJSON *rowid = cJSON_GetObjectItemCaseSensitive(row, "rowid");
        const cJSON *parent = cJSON_GetObjectItemCaseSensitive(row, "parent");
        printty("    a row of %s", STYLE.value,
                cJSON_IsString(table) ? table->valuestring : "?");
        printty(" (rowid %d) points at a missing row of %s\n", STYLE.value,
                cJSON_IsNumber(rowid) ? rowid->valueint : 0,
                cJSON_IsString(parent) ? parent->valuestring : "?");
    }

    int notes = 0;
    printty("\nNotes (not errors):\n", STYLE.heading);

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        char what[64];
        snprintf(what, sizeof(what), "%s no fish uses", e->noun);
        notes += print_notes(
            cJSON_GetObjectItemCaseSensitive(
                cJSON_GetObjectItemCaseSensitive(report, "unused"), e->plural),
            what, e->noun, "name");
    }

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        char what[64];
        snprintf(what, sizeof(what), "%s with only a name", e->noun);
        notes += print_notes(
            cJSON_GetObjectItemCaseSensitive(
                cJSON_GetObjectItemCaseSensitive(report, "only_a_name"),
                e->plural),
            what, e->noun, "name");
    }

    notes += print_notes(
        cJSON_GetObjectItemCaseSensitive(report, "fish_without_family"),
        "fish without a family", "fish", "scientific_name");
    notes += print_notes(
        cJSON_GetObjectItemCaseSensitive(report, "fish_without_genus"),
        "fish without a genus", "fish", "scientific_name");
    if (notes == 0) printty("  none\n", STYLE.dim);

    cJSON_Delete(report);

    if (problems > 0) {
        librefish_error(LIBREFISH_ERROR_DATABASE,
                        "database is damaged: %d problem(s) found", problems);
        librefish_error_hint("restore a backup, or export what can still be "
                             "read and import it into a new database");
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
