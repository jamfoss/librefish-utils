/**
 * @file dispatch.c
 * @brief The table level of the command line: 'librefish \<table\> \<verb\>'.
 *
 * main.c finds the table the first word names and calls
 * librefish_command_table() with the rest of the command line. This file
 * reads the second word, the verb, looks it up in VERBS[] and calls that
 * verb's function, passing the table along. Every table goes through here,
 * fish included: a table is a 'const librefish_entity_t *', and NULL is
 * fish (fish is not in ENTITIES[] yet).
 */

#include "commands.h"

/**
 * @brief One verb of the table commands: its name, alias, and the function
 *        that runs it. Every verb function has the same signature
 *        (librefish_verb_fn), so they all fit in one array.
 */
typedef struct {
    const char *name; /**< "modify": the word the user types */
    const char *alias; /**< "mod": a shorthand form, or NULL for none */
    librefish_verb_fn *run; /**< the function that runs it */
} verb_t;

/** @brief Every table verb, in the order the help page lists them, ending with
 * NULL. */
static const verb_t VERBS[] = {
    {"list", "ls", librefish_command_list},
    {"search", NULL, librefish_command_search},
    {"view", "info", librefish_command_view},
    {"add", "new", librefish_command_add},
    {"import", "imp", librefish_command_import_entries},
    {"modify", "mod", librefish_command_modify},
    {"delete", "del", librefish_command_delete},
    {"export", "exp", librefish_command_export},
    {"template", NULL, librefish_command_template},
    {NULL, NULL, NULL}};

/**
 * @brief Tells whether a word is a verb's name or alias.
 * @param verb The verb's row.
 * @param word The word the user typed.
 * @return true on a match.
 * @par Callers
 *      dispatch.c: librefish_command_table()
 */
static bool verb_matches(const verb_t *verb, const char *word)
{
    return strcmp(word, verb->name) == 0 ||
           (verb->alias != NULL && strcmp(word, verb->alias) == 0);
}

int librefish_command_table(const librefish_entity_t *table, int argc,
                            const char **argv, const char *db_path, bool force)
{
    /* The table's name for messages - fish has no entity description yet */
    const char *noun = (table != NULL) ? table->noun : "fish";

    if (argc < 1) {
        if (!output_json_mode()) librefish_command_table_help(table);
        librefish_error(LIBREFISH_ERROR_USAGE, "no subcommand given for %s",
                        noun);
        return EXIT_FAILURE;
    }

    const char *word = argv[0];
    printty_debug("calling %s command: %s\n", noun, word);

    if (librefish_command_is_help(word)) {
        librefish_command_table_help(table);
        return EXIT_SUCCESS;
    }

    /* Walk the array until the end marker. 'verb' points at one row at a
     * time, use verb++ to move it to the next row */
    for (const verb_t *verb = VERBS; verb->name != NULL; verb++) {
        if (verb_matches(verb, word)) {
            /* A call through a function pointer looks like a normal call.
             * argv still starts at the verb: argparse skips argv[0]. */
            return verb->run(table, argc, argv, db_path, force);
        }
    }

    librefish_error(LIBREFISH_ERROR_USAGE, "invalid command for %s: '%s'", noun,
                    word);
    librefish_error_hint("'" PROGRAM_NAME " %s -h' lists the commands", noun);
    return EXIT_FAILURE;
}
