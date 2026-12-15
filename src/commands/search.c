/**
 * @file search.c
 * @brief '\<table\> search \<pattern\>': the entries of one table that match;
 *        'librefish search \<pattern\>': every table at once.
 *
 * A pattern takes * and ? (SQLite GLOB, case sensitive); -G finds the plain
 * text anywhere, in any case. Fish searches its names and description; a
 * shared table its name and description. (--limit, one field only, is
 * left out of the command until v2.)
 */

#include "commands.h"

/**
 * @brief Whether LIBREFISH_DISABLE_GLOB turns -G on by default.
 * @return 1 when it is "1" or "true", else 0 (an int, as OPT_BOOLEAN writes
 *         an int).
 * @par Callers
 *      search.c: librefish_command_search(),
 *      search.c: librefish_command_search_all()
 */
static int glob_disabled_by_env(void)
{
    const char *env = getenv("LIBREFISH_DISABLE_GLOB");
    return env != NULL && (strcmp(env, "1") == 0 || strcmp(env, "true") == 0);
}

/**
 * @brief Prints the closing line of a text search: "Number of matches
 *        found: N", or "No matches found: 0".
 * @param matches The number of matches.
 * @par Callers
 *      search.c: librefish_command_search(),
 *      search.c: librefish_command_search_all()
 */
static void print_match_count(int matches)
{
    printty("%i\n",
            (sanitty_opts_t){
                .label = matches > 0 ? "Number of matches found"
                                     : "No matches found",
                .color_scope = SANITTY_SCOPE_TEXT,
                .style = SANITTY_STYLE_BOLD,
                .fg_color_256 = matches > 0
                                    ? LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN_256
                                    : LIBREFISH_PALETTE_DEFAULT_ORANGE_256,
                .fg_color = matches > 0 ? LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN
                                        : LIBREFISH_PALETTE_DEFAULT_ORANGE},
            matches);
}

/**
 * @brief The exit code of a search: success with a match, NOT_FOUND (3)
 *        without one, as for a missing entry.
 * @param matches The number of matches.
 * @return EXIT_SUCCESS or 3.
 * @par Callers
 *      search.c: librefish_command_search(),
 *      search.c: librefish_command_search_all()
 */
static int match_exit_code(int matches)
{
    return matches > 0
               ? EXIT_SUCCESS
               : librefish_error_exit_code_for(LIBREFISH_ERROR_NOT_FOUND);
}

int librefish_command_search(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path, bool force)
{
    (void)force;

    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;

    const char *fields_csv = NULL;
    const char *limit_str = NULL;
    /* By default, globbing should work naturally */
    int disable_glob = glob_disabled_by_env();

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('f', "fields", &fields_csv, HELP_OPT_FIELDS, NULL, 0, 0),
        /* OPT_STRING('l', "limit", &limit_str, HELP_OPT_LIMIT, NULL, 0, 0), */
        OPT_BOOLEAN('G', "disable-globbing", &disable_glob,
                    HELP_OPT_DISABLE_GLOB, NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "search", table);

    char epilog[512];
    snprintf(epilog, sizeof(epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s search '*Bass*'\n"
             "  " PROGRAM_NAME " %s search -G worm --fields 'id,%s'\n"
             "  " PROGRAM_NAME " %s search 'Bass' -G\n"
             "  " PROGRAM_NAME " --json --include-null %s search 'Striper' \\\n"
             "    --fields 'id,%s' \\\n"
             "    --disable-globbing\n",
             noun, noun, is_fish ? "common_name" : "name", noun, noun,
             is_fish ? "common_name" : "name");

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description, epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining < 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "no keyword or pattern provided for search");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    if (remaining > 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[1]);
        librefish_error_hint("use quotes for a pattern that contains spaces");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    /*
    if (limit_str != NULL && !is_fish) {
        librefish_error(
            LIBREFISH_ERROR_USAGE,
            "option flag --limit can only be used with the 'fish' subcommand");
        librefish_error_hint("a %s is searched by its name and description",
                             noun);
        return EXIT_FAILURE;
    }
    */

    if (!is_fish && !librefish_common_check_entity_fields(table, fields_csv)) {
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    const char *pattern = argv[0];
    cJSON *results = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    if (is_fish) {
        /*
        if (limit_str != NULL && strcmp(limit_str, "family") != 0 &&
            strcmp(limit_str, "genus") != 0 &&
            !librefish_db_field_is_valid(db, limit_str)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "invalid field name for --limit: %s", limit_str);
            librefish_error_hint(
                "use --help-more to list the available fields");
            goto cleanup;
        }
        */

        /* Functions in common (common.c) handle their own error reporting */
        if (!librefish_common_check_fields(db, fields_csv)) goto cleanup;

        printty_debug("starting search...\n");
        results = librefish_db_search(db, pattern, limit_str, fields_csv,
                                      disable_glob, !output_include_null());
        if (results == NULL) {
            /* Here, NULL is either meaning that there is nothing to search
             * (where SQLite reports no error) or a failed query */
            if (librefish_common_db_status(db) == LIBREFISH_OK) {
                librefish_error(
                    LIBREFISH_ERROR_NOT_FOUND, "no %s found matching: %s",
                    limit_str != NULL ? limit_str : "entry", pattern);
            } else {
                librefish_common_db_error(db, "search failed");
            }

            goto cleanup;
        }
    } else {
        results =
            librefish_db_entity_search(db, table, pattern, disable_glob != 0);
        if (results == NULL) {
            librefish_common_db_error(db, "failed to search the %s",
                                      table->plural);
            goto cleanup;
        }
    }

    int matches = cJSON_GetArraySize(results);

    if (output_json_mode()) {
        cJSON *response = cJSON_CreateObject();
        cJSON_AddItemToObject(response, "results", results);
        results = NULL;
        cJSON_AddNumberToObject(response, "matches_found", matches);
        output_json(response);
        cJSON_Delete(response);
    } else {
        char columns[256];
        librefish_common_list_columns(table, columns, sizeof(columns));
        const char *shown = fields_csv != NULL ? fields_csv
                            : is_fish          ? limit_str
                                               : columns;
        output_fish_list(results, shown);
        print_match_count(matches);
    }

    rc = match_exit_code(matches);

cleanup:
    librefish_db_close(db);
    cJSON_Delete(results);
    return rc;
}

int librefish_command_search_all(int argc, const char **argv,
                                 const char *db_path)
{
    int disable_glob = glob_disabled_by_env();

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_BOOLEAN(
            'G', "disable-globbing", &disable_glob,
            "find the text anywhere, in any case, instead of a * and ? pattern",
            NULL, 0, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_command(&help, "search");

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description,
                      "\nExamples:\n"
                      "  " PROGRAM_NAME " search '*Bass*'\n"
                      "  " PROGRAM_NAME " search -G spinning\n");
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining < 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "no keyword or pattern provided for search");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    if (remaining > 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[1]);
        librefish_error_hint("use quotes for a pattern that contains spaces");
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    int matches = 0;
    const char *pattern = argv[0];
    cJSON *fish = NULL;
    cJSON *all = cJSON_CreateObject();

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    fish = librefish_db_search(db, pattern, NULL,
                               "id,common_name,scientific_name,description",
                               disable_glob != 0, true);

    if (all == NULL || fish == NULL) {
        librefish_common_db_error(db, "search failed");
        goto cleanup;
    }

    matches += cJSON_GetArraySize(fish);
    cJSON_AddItemToObject(all, "fish", fish);

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        cJSON *rows =
            librefish_db_entity_search(db, e, pattern, disable_glob != 0);
        if (rows == NULL) {
            librefish_common_db_error(db, "failed to search the %s", e->plural);
            goto cleanup;
        }

        matches += cJSON_GetArraySize(rows);
        cJSON_AddItemToObject(all, e->plural, rows);
    }

    if (output_json_mode()) {
        cJSON_AddNumberToObject(all, "matches_found", matches);
        output_json(all);
    } else {
        /* Only the tables that have a match */
        bool first = true;
        if (cJSON_GetArraySize(fish) > 0) {
            librefish_common_print_section(NULL, fish, true);
            first = false;
        }

        for (int i = 0; i < librefish_db_entity_count(); i++) {
            const librefish_entity_t *e = librefish_db_entity_at(i);
            const cJSON *rows =
                cJSON_GetObjectItemCaseSensitive(all, e->plural);
            if (cJSON_GetArraySize(rows) == 0) continue;

            librefish_common_print_section(e, rows, first);
            first = false;
        }

        print_match_count(matches);
    }

    rc = match_exit_code(matches);

cleanup:
    librefish_db_close(db);
    cJSON_Delete(all);
    return rc;
}
