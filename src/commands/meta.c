/**
 * @file meta.c
 * @brief 'librefish meta': facts about the program (version, links), the
 *        libraries it is built with, and the database (path, size, schema
 *        version, row counts).
 */

#include "commands.h"

/* Dev Note:
 * This function handler does not have a single or well-defined backend
 * function that it relies on; instead, it references a bunch of helper
 * functions and global data, which is different behavior than most of the
 * other subcommand handler functions. */
int librefish_command_meta(int argc, const char **argv, const char *db_path)
{
    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_command(&help, "meta");

    static const char *const epilog = "\nExamples:\n"
                                      "  " PROGRAM_NAME " meta\n"
                                      "  " PROGRAM_NAME " --json meta\n";

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE, "unexpected argument provided");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) return EXIT_FAILURE;

    const char *table_fish = "fish";
    const char *table_families = "families";
    long fsize = librefish_db_file_size(db_path);
    int tables_count = librefish_db_table_count_all(db);
    int fish_count = librefish_db_table_count_entries(db, table_fish);
    int families_count = librefish_db_table_count_entries(db, table_families);
    int lures_count = librefish_db_table_count_entries(db, "lures");
    int baits_count = librefish_db_table_count_entries(db, "baits");
    int rods_count = librefish_db_table_count_entries(db, "rods");
    int schema_version = librefish_db_schema_version(db);

    if (tables_count < 0 || fish_count < 0 || families_count < 0 ||
        lures_count < 0 || baits_count < 0 || rods_count < 0 ||
        schema_version < 0) {
        librefish_error(LIBREFISH_ERROR_DATABASE,
                        "failed to read database metadata");
        librefish_db_close(db);
        return EXIT_FAILURE;
    }

    cJSON *mdata = cJSON_CreateObject();

    if (output_json_mode()) {
        cJSON_AddStringToObject(mdata, "software_name", SOFTWARE_NAME);
    }

    cJSON_AddStringToObject(mdata, "database_file", db_path);
    cJSON_AddNumberToObject(mdata, "database_schema_version", schema_version);
    cJSON_AddNumberToObject(mdata, "database_size", fsize);
    cJSON_AddNumberToObject(mdata, "number_of_database_tables", tables_count);
    cJSON_AddNumberToObject(mdata, "number_of_fish", fish_count);
    cJSON_AddNumberToObject(mdata, "number_of_fish_families", families_count);
    cJSON_AddNumberToObject(mdata, "number_of_lures", lures_count);
    cJSON_AddNumberToObject(mdata, "number_of_baits", baits_count);
    cJSON_AddNumberToObject(mdata, "number_of_rods", rods_count);
    cJSON_AddStringToObject(mdata, "sqlite_version", SQLITE_VERSION);
    cJSON_AddStringToObject(mdata, "binary_name", PROGRAM_NAME);
    cJSON_AddStringToObject(mdata, "binary_version", VERSION);
    cJSON_AddStringToObject(mdata, "author", PROGRAM_AUTHOR);
    cJSON_AddStringToObject(mdata, "website_url", URL);
    cJSON_AddStringToObject(mdata, "source_code_url", SOURCE_CODE_URL);

    if (output_json_mode()) {
        output_json(mdata);
    } else {
        printty(SOFTWARE_NAME " %s\n", STYLE.heading,
                style_glyph(STYLE.fish, stdout));
        output_metadata(mdata);
    }

    cJSON_Delete(mdata);
    librefish_db_close(db);
    return EXIT_SUCCESS;
}
