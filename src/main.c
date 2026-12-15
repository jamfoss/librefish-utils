/**
 * @file main.c
 * @brief The program's entry point: parses the global options, sets the
 *        run's output settings, and hands the command line to the command
 *        that its first word names (a table, or a database-wide command).
 */

#include "librefish.h"
#include "commands/commands.h"

/**
 * @brief Runs one librefish command.
 *
 * Order: global options (--path, --json, --units, --force ...), then the
 * environment fallbacks (LIBREFISH_DB_PATH, LIBREFISH_UNITS,
 * LIBREFISH_INCLUDE_NULL), then the
 * command; the result goes through librefish_error_finish(), which also
 * prints the JSON error in JSON mode.
 *
 * @param argc The argument count.
 * @param argv The arguments.
 * @return The exit code (see error.h).
 * @par Callers
 *      the C runtime (program entry point)
 */
int main(int argc, char **argv)
{
    /* Define global option flag variables */
    int force_flag = 0;
    int color_flag = 0;
    int no_color_flag = 0;
    int debug_flag = 0;
    int json_flag = 0;
    /* int verbose_flag = 0; Keep me, see below */
    int version_flag = 0;
    int include_null_flag = 0;
    const char *help_more_flag = NULL;
    const char *path_flag = NULL;
    const char *units_flag = NULL;
    output_unit_t units = OUTPUT_UNITS_METRIC;

    /* The command and table lists under the options are built from the
     * same rows as every command's own -h page (help.c). A local, like
     * how argparse keeps a pointer to it to write, track it, etc. */
    char epilog[2048];
    librefish_help_overview(epilog, sizeof(epilog));
    snprintf(epilog + strlen(epilog), sizeof(epilog) - strlen(epilog), "%s",
             "\n" SOFTWARE_NAME " database download: " DB_URL "\n"
             "Report any bugs to " SOURCE_CODE_URL "\n"
             "Full documentation " SOURCE_CODE_DOCS_URL "\n"
             "or available locally via: 'man librefish'");

    struct argparse_option global_options[] = {
        OPT_HELP(),
        OPT_STRING('p', "path", &path_flag, HELP_OPT_PATH, NULL, 0, 0),
        OPT_BOOLEAN('c', "color", &color_flag, HELP_OPT_COLOR, NULL, 0,
                    OPT_NONEG),
        OPT_BOOLEAN('n', "no-color", &no_color_flag, HELP_OPT_NO_COLOR, NULL, 0,
                    0),
        OPT_BOOLEAN('N', "include-null", &include_null_flag,
                    HELP_OPT_INCLUDE_NULL, NULL, 0, OPT_NONEG),
        OPT_BOOLEAN('D', "debug", &debug_flag, HELP_OPT_DEBUG, NULL, 0, 0),
        OPT_BOOLEAN('j', "json", &json_flag, HELP_OPT_JSON, NULL, 0, 0),
        OPT_STRING('u', "units", &units_flag, HELP_OPT_UNITS, NULL, 0, 0),
        OPT_STRING('H', "help-more", &help_more_flag, HELP_OPT_HELP_MORE, NULL,
                   0, 0),
        OPT_BOOLEAN('F', "force", &force_flag, HELP_OPT_FORCE, NULL, 0, 0),
        /* As of now, verbose mode is unused but kept to conform with common
         * command-line program standards. It will be implemented in future
         * versions potentially.
        OPT_BOOLEAN('v', "verbose", &verbose_flag, "enable verbosity", NULL, 0,
                    0),
        */
        OPT_BOOLEAN('v', "version", &version_flag, HELP_OPT_VERSION, NULL, 0,
                    0),
        OPT_END(),
    };

    static const char *const usages[] = {
        PROGRAM_NAME " [OPTIONS] <command> [<subcommand> | [OPTIONS]]",
        NULL,
    };

    static const char *const description =
        "Administer a " SOFTWARE_NAME " database from the CLI.";

    struct argparse argparse;
    argparse_init(&argparse, global_options, usages,
                  ARGPARSE_STOP_AT_NON_OPTION);
    argparse_describe(&argparse, description, epilog);
    int remaining = argparse_parse(&argparse, argc, (const char **)argv);

    /* Set color mode based on detected inputs or defaults */
    if (color_flag) sanitty_force_color(true);
    if (no_color_flag) sanitty_force_color(false);

    sanitty_set_debug(debug_flag != 0);
    if (debug_flag) {
        printty_debug("debugging mode enabled\n");
        /* Keep me, see above
        verbose_flag = 1;
        printty_debug("verbose output has been enabled\n");
        */
    }

    /* Every command and error must know whether it needs to display as JSON
     * or not - any upper layers, such as the API and WebUI, depend on errors
     * displaying in JSON format */
    output_set_json_mode(json_flag != 0);

    if (version_flag) {
        if (output_json_mode()) {
            /* Simple enough to not need a cJSON object */
            printf("{\"version\": \"%s\"}\n", VERSION);
        } else {
            printty("%s\n", STYLE.value, VERSION);
        }

        return EXIT_SUCCESS;
    }

    /* Every command that displays output must know whether to include null
     * fields in the output or not, whether in JSON mode or human-readable */
    const char *include_null_env = getenv("LIBREFISH_INCLUDE_NULL");
    if (include_null_env != NULL && (strcmp(include_null_env, "1") == 0 ||
                                     strcmp(include_null_env, "true") == 0)) {
        include_null_flag = 1;
    }

    output_set_include_null(include_null_flag != 0);

    /* Note before our first _error call - all the errors and hints are
     * handled based on whether we are in JSON output mode or not. */

    /* Checks and validation for globally-scoped flags/options */
    printty_debug("checking database path flag and environment variable\n");
    if (path_flag == NULL) path_flag = getenv("LIBREFISH_DB_PATH");

    printty_debug("checking display units flag and environment variable\n");
    if (units_flag == NULL) units_flag = getenv("LIBREFISH_UNITS");
    if (units_flag != NULL && units_flag[0] != '\0') {
        /* Check the user's input against valid options */
        if (!librefish_util_parse_units(units_flag, &units)) {
            librefish_error(LIBREFISH_ERROR_USAGE,
                            "invalid unit display type specified: %s",
                            units_flag);
            librefish_error_hint(
                "select a unit type of 'metric', 'imperial', or 'both'");
            return librefish_error_finish(EXIT_FAILURE);
        }
    }

    /* Set unit measurement display type based on detected inputs or default */
    output_set_units(units);

    /* Additional sub-help flags for displaying useful information */
    if (help_more_flag != NULL) {
        int rc = librefish_command_help(path_flag, help_more_flag);
        return librefish_error_finish(rc);
    }

    if (remaining < 1) {
        librefish_error(LIBREFISH_ERROR_USAGE, "no command provided");
        librefish_error_hint("use -h or --help to display a list of all "
                             "commands and option flags");
        librefish_common_usage(&argparse);
        return librefish_error_finish(EXIT_FAILURE);
    }

    /* After parsing with STOP_AT_NON_OPTION, argv[0] is now the first
     * leftover token - the subcommand name - and 'remaining' is how
     * many leftover tokens there are in total (the subcommand name
     * plus whatever args/flags follow it) */
    int rc = EXIT_FAILURE;
    const char *command = argv[0];
    const char **args = (const char **)argv;
    printty_debug("calling subcommand: %s\n", command);

    /* A table's name (singular or plural) runs that table's commands,
     * with argv[0] being the verb */
    const librefish_entity_t *table = librefish_db_entity_find(command);

    if (strcmp(command, "fish") == 0 || table != NULL) {
        rc = librefish_command_table(table, remaining - 1, args + 1, path_flag,
                                     force_flag);
    } else if (strcmp(command, "init") == 0 || strcmp(command, "initdb") == 0) {
        rc = librefish_command_init(remaining, args, path_flag, force_flag);
    } else if (strcmp(command, "list") == 0 || strcmp(command, "ls") == 0) {
        rc = librefish_command_list_all(remaining, args, path_flag);
    } else if (strcmp(command, "search") == 0) {
        rc = librefish_command_search_all(remaining, args, path_flag);
    } else if (strcmp(command, "import") == 0 || strcmp(command, "imp") == 0) {
        rc = librefish_command_import(remaining, args, path_flag, force_flag);
    } else if (strcmp(command, "export") == 0 || strcmp(command, "exp") == 0) {
        rc = librefish_command_export_all(remaining, args, path_flag,
                                          force_flag);
    } else if (strcmp(command, "meta") == 0 ||
               strcmp(command, "metadata") == 0) {
        rc = librefish_command_meta(remaining, args, path_flag);
    } else if (strcmp(command, "check") == 0) {
        rc = librefish_command_check(remaining, args, path_flag);
    } else {
        librefish_error(LIBREFISH_ERROR_USAGE, "invalid command: '%s'",
                        command);
        librefish_error_hint(
            "use -h or --help to display a list of all commands and tables");
    }

    printty_debug("command return: %i\n", rc);

    /* Bug fix from pre-v1 fuzz tests: prevent failed redirection or write
     * to filesystem returning 0 even when unsuccessful or an error
     * occurred. One example is when disk space is full, output rediction
     * still reported success even the program should have failed since it
     * only actually wrote partial results before running out of space. */
    if (fflush(stdout) != 0 || ferror(stdout)) {
        if (rc == EXIT_SUCCESS) {
            librefish_error(LIBREFISH_ERROR_FILE_IO,
                            "cannot write the output, an I/O error occurred");
            rc = EXIT_FAILURE;
        }
    }

    /* Exit failure from a command is equivalent to looking up the status
     * that a librefish_error() call recorded, and any other value is
     * returned as-is. */
    return librefish_error_finish(rc);
}
