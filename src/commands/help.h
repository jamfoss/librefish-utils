/**
 * @file help.h
 * @brief The help text of the command line, kept in one place.
 *
 * Option help strings are macros: string literals, so they can be joined
 * with other literals at compile time ("..." PROGRAM_NAME "...") and used
 * anywhere a literal can. Each option has ONE text, used by every command
 * that has the option; reword it here and every -h page follows.
 *
 * Long explanations belong in the man page, not here: a help line says
 * what the option does in a few words.
 */

#ifndef LIBREFISH_HELP_H
#define LIBREFISH_HELP_H

/* -------- Global flags -------- */

/** @brief Help text of the --path option. */
#define HELP_OPT_PATH         "path to the local database file"
/** @brief Help text of the --color option. */
#define HELP_OPT_COLOR        "enable colorized output"
/** @brief Help text of the --no-color option. */
#define HELP_OPT_NO_COLOR     "disable colorized output"
/** @brief Help text of the --include-null option. */
#define HELP_OPT_INCLUDE_NULL "include null fields in output"
/** @brief Help text of the --debug option. */
#define HELP_OPT_DEBUG        "enable debugging mode"
/** @brief Help text of the --json option. */
#define HELP_OPT_JSON         "format data output as JSON"
/** @brief Help text of the --units option. */
#define HELP_OPT_UNITS        "display mode for units of measurement"
/** @brief Help text of the --help-more option. */
#define HELP_OPT_HELP_MORE \
    "show more contextual help topics from: all, tables, fields, <keyword>"
/** @brief Help text of the --force option. */
#define HELP_OPT_FORCE   "ignore warnings and force operations, never prompt"
/** @brief Help text of the --version option. */
#define HELP_OPT_VERSION "output version information and exit"

/* -------- Subcommand flags -------- */

/** @brief Help text of the --check option. */
#define HELP_OPT_CHECK "only show what import would do, dry run"
/** @brief Help text of the --disable-globbing option. */
#define HELP_OPT_DISABLE_GLOB \
    "disable globbing patterns, find text anywhere in any case"
/** @brief Help text of the --edit option. */
#define HELP_OPT_EDIT           "load the text editor with entry data"
/** @brief Help text of the --editor option. */
#define HELP_OPT_EDITOR         "text editor program to use"
/** @brief Help text of the --fields option. */
#define HELP_OPT_FIELDS         "filter displayed results by column name"
/** @brief Help text of the --from option. */
#define HELP_OPT_FROM           "path to a JSON file containing data to load"
/** @brief Help text of the --include-images option. */
#define HELP_OPT_INCLUDE_IMAGES "include image data, base64 encoded"
/** @brief Help text of the --limit option. */
#define HELP_OPT_LIMIT          "limit the search to only one field"
/** @brief Help text of the --no-images option. */
#define HELP_OPT_NO_IMAGES      "exclude images from export"
/** @brief Help text of the --output option. */
#define HELP_OPT_OUTPUT         "write data to a file instead of stdout"
/** @brief Help text of the --where option. */
#define HELP_OPT_WHERE          "filter results with FIELD=VALUE statements (repeatable)"
/** @brief Help text of the --with-links option. */
#define HELP_OPT_WITH_LINKS     "include links to other table data in a JSON bundle"

/* ---- help.c: descriptions and usage lines ---- */

/**
 * @brief What argparse needs for one command's -h page: its usage line and
 *        its description, built from the command's row in help.c.
 *
 * argparse keeps POINTERS to these texts (it does not copy them), and
 * 'usages' points into 'usage' of this same struct. So a librefish_help_t
 * must stay where it is, as a local variable of the command function,
 * for as long as that function uses its argparse: never copy it into
 * another variable and use the copy.
 */
typedef struct {
    char usage[256]; /**< "librefish rod delete \<id | name\>" */
    char description[256]; /**< "\nDelete an entry in rod." */
    const char *usages[2]; /**< {usage, NULL}: what argparse_init() takes */
} librefish_help_t;

/**
 * @brief Fills @p help for a table verb: 'librefish \<table\> \<verb\>'.
 * @param help  The struct to fill (a local of the calling command).
 * @param verb  The verb's name in help.c ("delete").
 * @param table The table; NULL is fish.
 * @par Callers
 *      9 functions in 9 files: add.c, delete.c, export.c, import.c, list.c,
 *      modify.c, search.c, template.c, view.c
 */
void librefish_help_prepare_verb(librefish_help_t *help, const char *verb,
                                 const librefish_entity_t *table);

/**
 * @brief Fills @p help for a database-wide command: 'librefish \<command\>'.
 * @param help    The struct to fill (a local of the calling command).
 * @param command The command's name in help.c ("init").
 * @par Callers
 *      check.c: librefish_command_check(),
 *      export.c: librefish_command_export_all(), import.c: run_import(),
 *      init.c: librefish_command_init(),
 *      list.c: librefish_command_list_all(),
 *      meta.c: librefish_command_meta(),
 *      search.c: librefish_command_search_all()
 */
void librefish_help_prepare_command(librefish_help_t *help,
                                    const char *command);

/**
 * @brief Writes the command and table lists of 'librefish -h' (the epilog
 *        main.c gives argparse), from the rows in help.c.
 * @param out      Where the text goes; it is cut, never overrun, when
 *                 longer than @p out_size.
 * @param out_size The size of @p out.
 * @par Callers
 *      main.c: main()
 */
void librefish_help_overview(char *out, size_t out_size);

#endif
