/**
 * @file help.c
 * @brief The one place the commands' descriptions and usage lines live.
 *
 * Every table verb ('librefish rod delete') and every database-wide
 * command ('librefish init') has one row here: its arguments and a short
 * description. Each command file asks for its row with
 * librefish_help_prepare_verb() or librefish_help_prepare_command(), and
 * gives the result to argparse; so the text is written once, and every
 * -h page uses it. Long explanations belong in the man page.
 *
 * Two placeholders are filled in per table:
 *   TABLE  the table's noun ("rod"; "fish")
 *   NAME   how an entry is named ("name"; for fish "scientific_name")
 */

#include <stdarg.h>
#include "commands.h"

/**
 * @brief One row of help: a verb or command, its arguments, and a short
 *        description (TABLE and NAME are filled in per table).
 */
typedef struct {
    const char *name; /* command name */
    const char *args; /**< required arguments, or "" for none */
    const char *text; /**< description text */
} help_entry_t;

/* Subcommands, specific to each entity (table) */
/** @brief The table verbs, the same row for every table; ends with NULL. */
static const help_entry_t VERB_HELP[] = {
    {"list", "[OPTIONS]", "List entries in TABLE and optionally apply filters"},
    {"search", "<keyword | pattern> [OPTIONS]",
     "Find entries in TABLE matching a keyword or pattern"},
    {"view", "<id | NAME> [OPTIONS]", "View an entry in TABLE"},
    {"add", "[OPTIONS]",
     "Add an entry in TABLE using a text editor with an empty template"},
    {"import", "<file> [<file> ...] [--check]",
     "Import entry data to TABLE from JSON files"},
    {"modify", "<id | NAME> [OPTIONS]",
     "Modify an entry in TABLE, either in the editor or from a file"},
    {"delete", "<id | NAME>", "Delete an entry in TABLE"},
    {"export", "<id | NAME> [OPTIONS]",
     "Export an entry from TABLE in JSON format"},
    {"template", "[OPTIONS]",
     "Generate a template for editing and importing TABLE entry data"},
    {NULL, NULL, NULL}, /* the end marker */
};

/* Top-level commands, non-specific to single entities (tables) */
/** @brief The commands over the whole database; ends with NULL. */
static const help_entry_t COMMAND_HELP[] = {
    {"init", "", "Create a new database or replace an existing one"},
    {"list", "[OPTIONS]", "List all entries"},
    {"search", "<keyword | pattern> [OPTIONS]",
     "Find all entries matching a keyword or pattern"},
    {"import", "<bundle> [<bundle> ...] [--check]",
     "Import database entries as JSON bundles or a full database export"},
    {"export", "[OPTIONS]",
     "Export all database entries as a single JSON bundle"},
    {"meta", "", "Show facts about the database and the program"},
    {"check", "", "Check the database for issues and list improvement notes"},
    {NULL, NULL, NULL},
};

/** @brief One table's short line ('librefish -h') and page summary ('librefish
 * rod -h'). */
typedef struct {
    const char *noun; /**< "rod" */
    const char *short_text; /**< the line in 'librefish -h' */
    const char *summary; /**< the top of 'librefish rod -h' */
} table_help_t;

/** @brief Every table, fish first; ends with NULL. */
static const table_help_t TABLE_HELP[] = {
    {"fish", "Fish species", "Fish data with links to all other entities"},
    {"rod", "Rod setups",
     "Rods with their reel, line, leader and hooks, shared by every fish it "
     "suits"},
    {"lure", "Lures", "Artificial lures, shared by every fish they catch"},
    {"bait", "Baits",
     "Natural and prepared baits, shared by every fish they catch"},
    {"family", "Families", "Fish families, shared by the fish in them"},
    {"genus", "Genera", "Genera, shared by the fish in them"},
    {NULL, NULL, NULL},
};

/* Replace placeholder text such as 'TABLE' or 'NAME' in the rows above */
/**
 * @brief Copies text with every occurrence of a placeholder replaced. The
 *        text stays data, never a printf format, so a '%' in it is safe.
 * @param out      Receives the result (cut to fit).
 * @param out_size The size of @p out.
 * @param text     The text.
 * @param word     The placeholder, e.g. "TABLE".
 * @param with     What replaces it.
 * @par Callers
 *      help.c: fill_help(), help.c: librefish_command_table_help(),
 *      help.c: table_help_json()
 */
static void replace_word(char *out, size_t out_size, const char *text,
                         const char *word, const char *with)
{
    size_t used = 0;
    const char *rest = text;
    const char *found = strstr(rest, word);

    out[0] = '\0';
    while (found != NULL && used < out_size) {
        int n = snprintf(out + used, out_size - used, "%.*s%s",
                         (int)(found - rest), rest, with);
        if (n < 0) return;
        used += (size_t)n;
        rest = found + strlen(word);
        found = strstr(rest, word);
    }

    if (used < out_size) snprintf(out + used, out_size - used, "%s", rest);
}

/**
 * @brief Finds a row by name; the loop stops at the end marker.
 * @param list VERB_HELP or COMMAND_HELP.
 * @param name The verb or command.
 * @return The row, or NULL.
 * @par Callers
 *      help.c: librefish_help_prepare_command(),
 *      help.c: librefish_help_prepare_verb()
 */
static const help_entry_t *find_entry(const help_entry_t *list,
                                      const char *name)
{
    for (const help_entry_t *entry = list; entry->name != NULL; entry++) {
        if (strcmp(entry->name, name) == 0) return entry;
    }

    return NULL;
}

/* Fills help from one row, 'words' is what comes before the arguments
 * (e.g. "rod delete", or 'noun' and 'entry_name' fill the placeholders.
 * Writes every member before anything reads one. */
/**
 * @brief Fills a librefish_help_t from one row: the usage line, the
 *        description, and the usages array pointing into the same struct.
 * @param help       The struct to fill.
 * @param entry      The row, or NULL (a program mistake: no arguments, no
 *                   description).
 * @param words      What comes before the arguments ("rod delete", "init").
 * @param noun       Replaces TABLE.
 * @param entry_name Replaces NAME ("name" or "scientific_name").
 * @par Callers
 *      help.c: librefish_help_prepare_command(),
 *      help.c: librefish_help_prepare_verb()
 */
static void fill_help(librefish_help_t *help, const help_entry_t *entry,
                      const char *words, const char *noun,
                      const char *entry_name)
{
    /* An unknown name is a mistake in the program, not the user's it still
     * gets a usage line, with no arguments and no description */
    const char *args = entry != NULL ? entry->args : "";
    const char *text = entry != NULL ? entry->text : "";

    char filled_args[128];
    replace_word(filled_args, sizeof(filled_args), args, "NAME", entry_name);

    char filled_text[192];
    replace_word(filled_text, sizeof(filled_text), text, "TABLE", noun);

    /* librefish rod delete "<id | name>" - no trailing space without args */
    snprintf(help->usage, sizeof(help->usage), PROGRAM_NAME " %s%s%s", words,
             filled_args[0] != '\0' ? " " : "", filled_args);

    snprintf(help->description, sizeof(help->description), "\n%s%s",
             filled_text, filled_text[0] != '\0' ? "." : "");

    help->usages[0] = help->usage;
    help->usages[1] = NULL;
}

/**
 * @brief The summary of a table, for the top of its page.
 * @param noun The table's noun.
 * @return The summary, or "".
 * @par Callers
 *      help.c: librefish_command_table_help(), help.c: table_help_json()
 */
static const char *table_summary(const char *noun)
{
    for (const table_help_t *t = TABLE_HELP; t->noun != NULL; t++) {
        if (strcmp(t->noun, noun) == 0) return t->summary;
    }

    return "";
}

/* Appends formatted text at out[*used], never past out_size, and when the
 * length of text being used by snprintf does not fit, *used stops at the
 * end of the buffer (the text is cut, never overrun), so a later call
 * cannot compute a position past the end. */
/**
 * @brief Appends printf-formatted text at out[*used], never past out_size.
 * @param out      The buffer.
 * @param out_size The size of @p out.
 * @param used     How much of @p out is filled; moved forward, and stopped
 *                 at the end of the buffer when the text does not fit.
 * @param fmt      A printf format, then its arguments.
 * @par Callers
 *      db.c: librefish_db_insert_row(), db.c: librefish_db_update_row(),
 *      help.c: librefish_help_overview()
 */
static void append(char *out, size_t out_size, size_t *used, const char *fmt,
                   ...) __attribute__((format(printf, 4, 5)));

static void append(char *out, size_t out_size, size_t *used, const char *fmt,
                   ...)
{
    if (*used >= out_size) return;

    va_list args;
    va_start(args, fmt);
    int n = vsnprintf(out + *used, out_size - *used, fmt, args);
    va_end(args);

    if (n < 0) return;
    *used += (size_t)n;
    if (*used >= out_size) *used = out_size - 1;
}

/**
 * @brief Prints a table's help page as one JSON document (--json):
 *        {"table", "summary", "commands": [...], "fields": [...]}.
 * @param table The table, or NULL for fish (no "fields").
 * @param noun  The table's noun.
 * @par Callers
 *      help.c: librefish_command_table_help()
 */
static void table_help_json(const librefish_entity_t *table, const char *noun)
{
    cJSON *page = cJSON_CreateObject();
    if (page == NULL) return;

    cJSON_AddStringToObject(page, "table", noun);
    cJSON_AddStringToObject(page, "summary", table_summary(noun));

    cJSON *commands = cJSON_AddArrayToObject(page, "commands");
    for (const help_entry_t *v = VERB_HELP; v->name != NULL; v++) {
        char text[256];
        replace_word(text, sizeof(text), v->text, "TABLE", noun);

        cJSON *command = cJSON_CreateObject();
        cJSON_AddStringToObject(command, "command", v->name);
        cJSON_AddStringToObject(command, "description", text);
        cJSON_AddItemToArray(commands, command);
    }

    if (table != NULL) {
        cJSON *fields = cJSON_AddArrayToObject(page, "fields");
        cJSON_AddItemToArray(fields, cJSON_CreateString("name"));
        for (int i = 0; i < table->field_count; i++) {
            cJSON_AddItemToArray(fields,
                                 cJSON_CreateString(table->fields[i].name));
        }

        if (table->image_column != NULL) {
            cJSON_AddItemToArray(fields, cJSON_CreateString("thumbnail"));
            cJSON_AddItemToArray(fields, cJSON_CreateString("primary_photo"));
            cJSON_AddItemToArray(fields, cJSON_CreateString("photos"));
        }
    }

    output_json(page);
    cJSON_Delete(page);
}

/* -------- Public functions -------- */

void librefish_help_prepare_verb(librefish_help_t *help, const char *verb,
                                 const librefish_entity_t *table)
{
    const char *noun = table != NULL ? table->noun : "fish";

    /* Build the help string noun-verb style for nested subcommands,
     * e.g. 'rod view' or 'fish export' */
    char words[64];
    snprintf(words, sizeof(words), "%s %s", noun, verb);

    fill_help(help, find_entry(VERB_HELP, verb), words, noun,
              table != NULL ? "name" : "scientific_name");
}

void librefish_help_prepare_command(librefish_help_t *help, const char *command)
{
    /* Build the help string noun-verb style for top-level subcommands,
     * e.g. 'list' or 'meta' */
    fill_help(help, find_entry(COMMAND_HELP, command), command, "", "");
}

void librefish_help_overview(char *out, size_t out_size)
{
    size_t used = 0;
    out[0] = '\0';

    append(out, out_size, &used, "\nCommands:\n");
    for (const help_entry_t *c = COMMAND_HELP; c->name != NULL; c++) {
        append(out, out_size, &used, "    %-10s %s\n", c->name, c->text);
    }

    for (const table_help_t *t = TABLE_HELP; t->noun != NULL; t++) {
        append(out, out_size, &used, "    %-10s %s\n", t->noun, t->short_text);
    }
}

void librefish_command_table_help(const librefish_entity_t *table)
{
    const char *noun = table != NULL ? table->noun : "fish";

    if (output_json_mode()) {
        table_help_json(table, noun);
        return;
    }

    printf("Usage: " PROGRAM_NAME
           " %s <command> [<args> | [OPTIONS]]\n\n%s\n\nCommands:\n",
           noun, table_summary(noun));

    for (const help_entry_t *v = VERB_HELP; v->name != NULL; v++) {
        char text[256];
        replace_word(text, sizeof(text), v->text, "TABLE", noun);
        printf("    %-10s %s\n", v->name, text);
    }

    if (table != NULL) {
        printf("\nFields:\n    name");
        for (int i = 0; i < table->field_count; i++) {
            printf(", %s", table->fields[i].name);
        }

        if (table->image_column != NULL) {
            printf(", thumbnail, primary_photo, photos");
        }

        printf("\n");
    } else {
        printf("\nFields:\n    '" PROGRAM_NAME
               " fish template' shows every field; --help-more shows their "
               "types\n");
    }

    printf("\n'" PROGRAM_NAME
           " %s <command> -h' shows the options of one command;\n"
           "'" PROGRAM_NAME
           " --help-more fields' explains words, parameters, and data types.\n",
           noun);
}

bool librefish_command_is_help(const char *word)
{
    return strcmp(word, "-h") == 0 || strcmp(word, "--help") == 0 ||
           strcmp(word, "help") == 0;
}
