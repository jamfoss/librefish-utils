/**
 * @file commands.h
 * @brief The command layer: every subcommand's entry point, and the helpers
 *        they share (common.c), the JSON input (input.c), images
 *        (images.c) and imports (import.c).
 *
 * The command layer reads the command line, calls the database layer
 * (db.h) and prints results (output.h). Every function declared here that
 * can fail reports its own error (error.h) before returning, so a caller
 * only cleans up and returns.
 */

#ifndef LIBREFISH_COMMANDS_H
#define LIBREFISH_COMMANDS_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#include "../db.h"
#include "../error.h"
#include "../style.h"
#include "../util.h"
#include "../librefish.h"
#include "../output.h"
#include "../words.h"
#include "../../vendor/b64lite.h"
#include "../../vendor/argparse.h"
#include "../../vendor/sqlite3.h"
#include "../../vendor/cJSON.h"
#include "help.h"

/**
 * @brief One image as given in an entry's JSON, before and after its data
 *        is loaded. Text members point into the JSON (not owned); blob is
 *        owned and freed by librefish_images_free().
 */
typedef struct {
    bool given; /**< the key was in the JSON */
    int id; /**< on modify: a stored photo to keep (0: none) */
    const char *path; /**< a file to read, or NULL */
    const char *base64; /**< base64 data, or NULL */
    const char *filename; /**< the name to store, or NULL */
    const char *mime; /**< the type, or NULL (worked out) */
    bool caption_given; /**< "caption" was in the object */
    const char *caption; /**< the caption (NULL clears it) */
    unsigned char *blob; /**< the loaded bytes (owned) */
    size_t blob_size; /**< the number of loaded bytes */
} librefish_image_input_t;

/** @brief Room for one value per shared table (librefish_db_entity_count() <=
 * this). */
#define LIBREFISH_TABLES_MAX 8

/** @brief The images given in one entry's JSON (a fish, lure, bait or rod). */
typedef struct {
    librefish_image_input_t thumbnail; /**< "thumbnail" */
    librefish_image_input_t primary_photo; /**< "primary_photo" */
    librefish_image_input_t
        photos[LIBREFISH_MAX_PHOTOS]; /**< "photos", in order */
    int photo_count; /**< the number of photos */
    bool photos_given; /**< a photo list was given: it replaces */
    bool clear_thumbnail; /**< null was given */
    bool clear_primary_photo; /**< given as null */
    bool clear_photos; /**< given as null or [] */
} librefish_images_input_t;

/**
 * @brief The signature every table verb has, so they fit in one array
 *        (VERBS[] in dispatch.c).
 *
 * A typedef of a function type, not of a pointer: 'librefish_verb_fn *run'
 * declares a pointer to such a function.
 *
 * @param table   The table the command names; NULL is fish.
 * @param argc    The verb and its arguments.
 * @param argv    The verb and its arguments (argv[0] is the verb).
 * @param db_path The database path.
 * @param force   true when --force was given.
 * @return The process exit code for the command.
 */
typedef int librefish_verb_fn(const librefish_entity_t *table, int argc,
                              const char **argv, const char *db_path,
                              bool force);

/**
 * @brief '\<table\> add': adds an entry in a text editor, from an empty
 *        template, through the import code (by name).
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_add(const librefish_entity_t *table, int argc,
                          const char **argv, const char *db_path, bool force);

/**
 * @brief 'librefish check': SQLite's integrity check, the links between
 *        tables, and notes (unused entries, empty ones, fish without a family
 *        or genus). Exit 1 when the database is damaged.
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_check(int argc, const char **argv, const char *db_path);

/**
 * @brief '\<table\> delete': deletes one entry, after showing it and asking
 *        (unless --force); a shared entry's links go with it, the fish stay.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_delete(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path,
                             bool force);

/**
 * @brief '\<table\> export': writes one entry as JSON (stdout or --output); a
 *        fish with --with-links becomes a bundle with its gear.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_export(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path,
                             bool force);

/**
 * @brief '--help-more TOPIC': "tables", "fields", "all", or a field name
 *        (its words and meanings). Only tables and fields open the
 *        database.
 * @param db_path The database path.
 * @param mode    The topic.
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_help(const char *db_path, const char *mode);

/**
 * @brief '\<table\> view': shows one entry; a shared entry also lists the fish
 *        that use it.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_view(const librefish_entity_t *table, int argc,
                           const char **argv, const char *db_path, bool force);

/**
 * @brief 'librefish import': bundle files (a whole database, or a fish with
 *        its gear), all or nothing; --check is a dry run.
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_import(int argc, const char **argv, const char *db_path,
                             bool force);

/**
 * @brief 'librefish init': creates a database (replacing an existing one only
 *        after asking, or with --force).
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_init(int argc, const char **argv, const char *db_path,
                           bool force);

/**
 * @brief '\<table\> list': every entry of a table; fish can be filtered with
 *        --where.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_list(const librefish_entity_t *table, int argc,
                           const char **argv, const char *db_path, bool force);

/**
 * @brief 'librefish meta': facts about the program, the libraries and the
 *        database (table counts, schema version).
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_meta(int argc, const char **argv, const char *db_path);

/**
 * @brief '\<table\> modify': changes one entry in a text editor (as it is now)
 *        or --from a JSON file.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_modify(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path,
                             bool force);
/**
 * @brief '\<table\> search': the entries whose names or description match a
 *        pattern; fish can search one field (--limit).
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_search(const librefish_entity_t *table, int argc,
                             const char **argv, const char *db_path,
                             bool force);

/**
 * @brief '\<table\> template': an empty entry to fill in, printed, written to
 *        --output, or opened in an editor.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_template(const librefish_entity_t *table, int argc,
                               const char **argv, const char *db_path,
                               bool force);

/**
 * @brief Runs a table command: 'librefish rod view 3'. Reads the verb and
 *        calls its function from VERBS[], or prints the table's help page.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_table(const librefish_entity_t *table, int argc,
                            const char **argv, const char *db_path, bool force);

/**
 * @brief Prints a table's help page ('librefish rod -h'): its summary, its
 *        verbs (from the help table in help.c) and its fields; JSON with
 *        --json.
 * @param table The table; NULL is fish.
 * @par Callers
 *      dispatch.c: librefish_command_table()
 */
void librefish_command_table_help(const librefish_entity_t *table);

/**
 * @brief Tells whether a word in the place of a verb asks for help.
 * @param word The word.
 * @return true for "-h", "--help" and "help".
 * @par Callers
 *      dispatch.c: librefish_command_table()
 */
bool librefish_command_is_help(const char *word);

/**
 * @brief 'librefish list': every table at once, one section each.
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_list_all(int argc, const char **argv,
                               const char *db_path);

/**
 * @brief 'librefish search PATTERN': the names and descriptions of every
 *        table; exit 3 when nothing matches.
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_search_all(int argc, const char **argv,
                                 const char *db_path);

/**
 * @brief 'librefish export': the whole database as one bundle.
 * @param argc    The arguments, argv[0] being the command word.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      main.c: main()
 */
int librefish_command_export_all(int argc, const char **argv,
                                 const char *db_path, bool force);

/**
 * @brief '\<table\> import FILE...': entry files of one table (an object, or a
 *        list of them), by name, all or nothing; --check is a dry run.
 *
 * One of the table verbs dispatched through VERBS[] in dispatch.c (see
 * librefish_verb_fn for the shared parameters).
 *
 * @param table   The table; NULL is fish.
 * @param argc    The arguments, argv[0] being the verb itself.
 * @param argv    The arguments.
 * @param db_path The database path (--path or LIBREFISH_DB_PATH).
 * @param force   true when --force was given.
 * @return EXIT_SUCCESS, an exit code of its own (a search with no match
 *         returns 3), or EXIT_FAILURE after reporting an error.
 * @par Callers
 *      dispatch.c: VERBS[] (the table verb dispatcher)
 */
int librefish_command_import_entries(const librefish_entity_t *table, int argc,
                                     const char **argv, const char *db_path,
                                     bool force);

/* ---- Shared by various commands in common.c ---- */

/** @brief How a command opens the database (librefish_common_open_db()). */
typedef enum {
    LIBREFISH_OPEN_READ, /**< read-only; the schema version must match */
    LIBREFISH_OPEN_WRITE, /**< read and write; the schema version must match */
    LIBREFISH_OPEN_ANY, /**< read and write, any file (init looks at what it
                           replaces) */
    LIBREFISH_OPEN_CREATE /**< read and write, created when missing (init) */
} librefish_open_mode_t;

/**
 * @brief Opens the database for a command, reporting an error and a hint
 *        when it cannot.
 *
 * Checks, in order: a path was given (USAGE), the file exists unless the
 * mode creates it (FILE_NOT_FOUND), SQLite can open it (DATABASE), and for
 * READ and WRITE that it is a LibreFish database with this program's
 * table layout (schema version).
 *
 * @param path The database path, from --path or LIBREFISH_DB_PATH.
 * @param mode How to open it.
 * @return An open connection to close with librefish_db_close(), or NULL
 *         after reporting an error.
 * @par Callers
 *      16 functions in 13 files: add.c, check.c, delete.c, export.c,
 *      help_more.c, import.c, init.c, list.c, meta.c, modify.c, search.c,
 *      template.c, view.c
 */
sqlite3 *librefish_common_open_db(const char *path, librefish_open_mode_t mode);

/**
 * @brief Finds a fish by id or scientific name, reporting NOT_FOUND (exit
 *        3) when there is none, or the SQLite reason when the lookup
 *        itself failed.
 * @param db    An open connection.
 * @param ident The identifier the user typed.
 * @return The fish's id, or -1 after reporting an error.
 * @par Callers
 *      common.c: librefish_common_resolve_target()
 */
int librefish_common_resolve_fish(sqlite3 *db, const char *ident);

/**
 * @brief Finds the target of any table (an id, or a name; for fish a
 *        scientific name), reporting an error when there is none.
 * @param db    An open connection.
 * @param table The table; NULL is fish (librefish_common_resolve_fish()).
 * @param ident The identifier the user typed.
 * @return The id, or -1 after reporting an error.
 * @par Callers
 *      delete.c: librefish_command_delete(),
 *      export.c: librefish_command_export(),
 *      modify.c: librefish_command_modify(),
 *      view.c: librefish_command_view()
 */
int librefish_common_resolve_target(sqlite3 *db,
                                    const librefish_entity_t *table,
                                    const char *ident);

/**
 * @brief Checks that a verb got exactly one target, reporting a usage error
 *        and printing the usage when not.
 * @param argparse  The parser, for the usage text.
 * @param remaining What argparse_parse() returned: the words left over.
 * @param argv      Those words (argv[1] is the unexpected one, if any).
 * @param noun      The table's noun, for the message.
 * @return true when there is exactly one.
 * @par Callers
 *      delete.c: librefish_command_delete(),
 *      export.c: librefish_command_export(),
 *      modify.c: librefish_command_modify(),
 *      view.c: librefish_command_view()
 */
bool librefish_common_one_target(struct argparse *argparse, int remaining,
                                 const char **argv, const char *noun);

/**
 * @brief Reads the JSON that add or modify applies: from --from (a file, or
 *        '-' for standard input), or else from the text editor, which opens
 *        on @p initial (a template, or the entry as it is now).
 * @param from_path      The --from path, or NULL to use the editor.
 * @param editor         The --editor program, or NULL for $EDITOR.
 * @param initial        What the editor starts with (unused with --from).
 * @param unchanged      Set to true when the file was saved unchanged.
 * @param temp_path      Receives the editor's file path ("" with --from),
 *                       so a failed save can say where the edits are.
 * @param temp_path_size The size of @p temp_path.
 * @return A new JSON object to free with cJSON_Delete(), or NULL: after
 *         reporting an error, or when *unchanged is true.
 * @par Callers
 *      add.c: librefish_command_add(), modify.c: librefish_command_modify()
 */
cJSON *librefish_common_read_input(const char *from_path, const char *editor,
                                   const cJSON *initial, bool *unchanged,
                                   char *temp_path, size_t temp_path_size);

/**
 * @brief Reports a written entry of any table: "added fish entry: 4",
 *        "updated rod: 2", or the JSON form.
 * @param table  The table; NULL is fish.
 * @param action What happened: "added", "updated", "deleted" ...
 * @param id     The entry's id.
 * @par Callers
 *      add.c: librefish_command_add(), delete.c: librefish_command_delete(),
 *      modify.c: librefish_command_modify()
 */
void librefish_common_report_target_written(const librefish_entity_t *table,
                                            const char *action, int id);

/**
 * @brief Checks every name of a fish --fields list against the live
 *        schema (image slots allowed), reporting the first unknown one.
 * @param db  An open connection.
 * @param csv Comma-separated names; NULL or "all" always pass.
 * @return false after reporting an error.
 * @par Callers
 *      list.c: librefish_command_list(),
 *      search.c: librefish_command_search()
 */
bool librefish_common_check_fields(sqlite3 *db, const char *csv);

/**
 * @brief Checks every name of a --fields list against a shared table's
 *        fields (plus id and name), reporting the first unknown one.
 * @param table The shared table (fish uses librefish_common_check_fields()).
 * @param csv   Comma-separated names; NULL always passes.
 * @return false after reporting an error.
 * @par Callers
 *      list.c: librefish_command_list(),
 *      search.c: librefish_command_search()
 */
bool librefish_common_check_entity_fields(const librefish_entity_t *table,
                                          const char *csv);

/**
 * @brief The default list columns of a table: fish shows id and both names;
 *        a shared table id, name, and its first field when that is a word
 *        list (lure_type, reel_type ...).
 * @param table    The table; NULL is fish.
 * @param out      Receives the comma-separated columns.
 * @param out_size The size of @p out.
 * @par Callers
 *      common.c: librefish_common_print_section(),
 *      list.c: librefish_command_list(),
 *      search.c: librefish_command_search()
 */
void librefish_common_list_columns(const librefish_entity_t *table, char *out,
                                   size_t out_size);

/**
 * @brief Prints one section of a database-wide listing: "Rods (2)", then
 *        the rows in the table's default columns (or "none").
 * @param table The table; NULL is fish.
 * @param rows  The rows.
 * @param first false puts an empty line before the title.
 * @par Callers
 *      list.c: librefish_command_list_all(),
 *      search.c: librefish_command_search_all()
 */
void librefish_common_print_section(const librefish_entity_t *table,
                                    const cJSON *rows, bool first);

/**
 * @brief Classifies the last SQLite result of a connection as a status.
 *
 * Exact codes first (UNIQUE -> DUPLICATE; CHECK, NOT NULL, FOREIGN KEY ->
 * INVALID_VALUE), then the general category (read-only -> PERMISSION, I/O
 * or disk full -> FILE_IO, out of memory -> NO_MEMORY, busy or locked ->
 * DATABASE). Call it before any rollback or close: both replace the
 * remembered result.
 *
 * @param db The connection the failing call used.
 * @return LIBREFISH_OK when the last result was not an error (e.g. a lookup
 *         that found nothing), else the status.
 * @par Callers
 *      10 functions in 4 files: common.c, import.c, input.c, search.c
 */
librefish_error_status_t librefish_common_db_status(sqlite3 *db);

/**
 * @brief Reports a failed database call as "\<context\>: \<reason\>", with the
 *        status from librefish_common_db_status() and a hint for a
 *        read-only file.
 * @param db  The connection the failing call used.
 * @param fmt A printf format for the context, then its arguments.
 * @par Callers
 *      30 functions in 15 files: add.c, check.c, common.c, delete.c,
 *      export.c, help_more.c, images.c, import.c, init.c, input.c, list.c,
 *      modify.c, search.c, template.c, view.c
 */
void librefish_common_db_error(sqlite3 *db, const char *fmt, ...)
    SANITTY_PRINTF_FMT(2, 3);

/**
 * @brief Reports a failed file or system call as "\<context\>: \<reason\>",
 *        the status coming from librefish_error_from_errno().
 * @param saved_errno errno, saved right after the failing call.
 * @param fmt         A printf format for the context, then its arguments.
 * @par Callers
 *      common.c: librefish_common_edit_text(),
 *      common.c: librefish_common_read_fish_json(),
 *      export.c: write_export(), images.c: load_image(),
 *      import.c: read_import_file(), init.c: librefish_command_init()
 */
void librefish_common_file_error(int saved_errno, const char *fmt, ...)
    SANITTY_PRINTF_FMT(2, 3);

/**
 * @brief Asks the user to confirm a destructive operation. --force skips
 *        the question; in JSON mode nobody can answer, so without --force
 *        it reports a USAGE error instead of asking.
 * @param prompt The question, e.g. "delete this fish entry?".
 * @param force  true when --force was given.
 * @return true to go ahead; false when declined or refused (the caller
 *         stops; a refusal in JSON mode is already reported).
 * @par Callers
 *      common.c: librefish_common_confirm_overwrite_file(),
 *      delete.c: librefish_command_delete(), import.c: confirm_overwrites(),
 *      init.c: librefish_command_init(),
 *      modify.c: librefish_command_modify()
 */
bool librefish_common_confirm(const char *prompt, bool force);

/**
 * @brief Prints a command's usage after a usage error, except in JSON mode
 *        (where stdout holds only the JSON error).
 * @param argparse The command's parser.
 * @par Callers
 *      13 functions in 11 files: add.c, check.c, common.c, export.c,
 *      import.c, init.c, list.c, main.c, meta.c, search.c, template.c
 */
void librefish_common_usage(struct argparse *argparse);

/**
 * @brief Reports a written fish: "added fish entry: 4", or
 *        {"result": action, "id": id} in JSON mode.
 * @param action  What happened, in the past tense: "added", "updated",
 *                "deleted", "overwrote" ...
 * @param fish_id The fish.
 * @par Callers
 *      common.c: librefish_common_report_target_written(),
 *      import.c: report()
 */
void librefish_common_report_written(const char *action, int fish_id);
/**
 * @brief Reports a fish written from a file: "updated fish entry 3 from
 *        file: PATH", or the JSON form with "file_path".
 * @param action  What happened, in the past tense.
 * @param fish_id The fish.
 * @param path    The file (NULL prints "unknown").
 * @par Callers
 *      import.c: report(), modify.c: librefish_command_modify()
 */
void librefish_common_report_written_from_file(const char *action, int fish_id,
                                               const char *path);
/**
 * @brief Reports that the editor was closed without changes: "no changes
 *        made", or {"result": "unchanged"}.
 * @par Callers
 *      add.c: librefish_command_add(), modify.c: librefish_command_modify()
 */
void librefish_common_report_unchanged(void);

/**
 * @brief Reports a written shared entry: "added lure: 4", or JSON with
 *        "type".
 * @param action What happened, in the past tense.
 * @param noun   The table noun.
 * @param id     The entry's id.
 * @par Callers
 *      common.c: librefish_common_report_target_written(),
 *      import.c: report()
 */
void librefish_common_report_entity_written(const char *action,
                                            const char *noun, int id);

/**
 * @brief Checks a text value is not empty and at most LIBREFISH_TEXT_MAX
 *        bytes, reporting an error when it is.
 * @param key   The field, for messages.
 * @param value The text (not NULL).
 * @return false after reporting an error.
 * @par Callers
 *      images.c: add_photos_json(), images.c: add_single_json(),
 *      images.c: load_image(), images.c: read_image_object(),
 *      input.c: add_entity_item(), input.c: check_name(),
 *      input.c: resolve_text_value()
 */
bool librefish_common_check_text(const char *key, const char *value);

/* ---- input.c: turning JSON into database rows ---- */

/**
 * @brief Adds one fish from its JSON in one transaction: its row, then its
 *        lists and images. Nothing is written when any value is invalid.
 * @param db          An open connection.
 * @param root        The fish's JSON object (null values mean "not set").
 * @param fish_id_out Receives the new fish's id, or NULL.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: classify()
 */
bool librefish_input_add_fish_json(sqlite3 *db, cJSON *root, int *fish_id_out);

/**
 * @brief Changes one fish from JSON in one transaction: a given field is
 *        set, null clears it, a field left out is not changed, and a given
 *        list replaces the old one.
 * @param db      An open connection.
 * @param root    The changes.
 * @param fish_id The fish.
 * @return false after reporting an error (nothing is written).
 * @par Callers
 *      import.c: overwrite(), modify.c: librefish_command_modify()
 */
bool librefish_input_update_fish_json(sqlite3 *db, cJSON *root, int fish_id);

/**
 * @brief Replaces the look-alike links a fish declared with the named
 *        fish; links other fish declared to it are kept.
 * @param db           An open connection, inside a transaction.
 * @param fish_id      The fish.
 * @param names        A scientific name, a list of them, or null (clears).
 * @param skip_missing true to warn and skip a name that is not in the
 *                     database (an import whose files may not hold it);
 *                     false to report it as an error.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: run_items(), input.c: write_relations()
 */
bool librefish_input_write_similar(sqlite3 *db, int fish_id, const cJSON *names,
                                   bool skip_missing);

/**
 * @brief Adds one shared entry from its JSON, with its images, in one
 *        transaction.
 * @param db     An open connection.
 * @param e      The table.
 * @param root   The entry's JSON object (it needs a "name").
 * @param id_out Receives the new id, or NULL.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: classify()
 */
bool librefish_input_add_entity_json(sqlite3 *db, const librefish_entity_t *e,
                                     const cJSON *root, int *id_out);

/**
 * @brief Changes one shared entry from JSON, like a fish update; every fish
 *        that uses it sees the change.
 * @param db   An open connection.
 * @param e    The table.
 * @param root The changes.
 * @param id   The entry.
 * @return false after reporting an error.
 * @par Callers
 *      import.c: overwrite(), modify.c: librefish_command_modify()
 */
bool librefish_input_update_entity_json(sqlite3 *db,
                                        const librefish_entity_t *e,
                                        const cJSON *root, int id);

/* ---- images.c: the images of any owner, from JSON to the database ---- */

/**
 * @brief Tells whether a JSON key is an image field.
 * @param key The key.
 * @return true for "thumbnail", "primary_photo" and "photos".
 * @par Callers
 *      input.c: add_entity_item(), input.c: add_json()
 */
bool librefish_images_is_key(const char *key);

/**
 * @brief Reads one image key of an entry's JSON into @p in (no file is read
 *        yet: librefish_images_load() does that). null clears the image(s)
 *        on modify.
 * @param in        The images input.
 * @param key       "thumbnail", "primary_photo" or "photos".
 * @param item      The value.
 * @param is_update true for modify.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: add_entity_item(), input.c: add_json()
 */
bool librefish_images_add_json(librefish_images_input_t *in, const char *key,
                               const cJSON *item, bool is_update);

/**
 * @brief Reads the files and decodes the base64 of every given image, and
 *        checks each one's type and size.
 * @param in The images input.
 * @return false after reporting an error.
 * @par Callers
 *      input.c: collect_entity(), input.c: collect_json()
 */
bool librefish_images_load(librefish_images_input_t *in);

/**
 * @brief Writes the given images of one owner: sets, renames or clears the
 *        thumbnail and primary photo, and replaces the photo list.
 * @param db           An open connection, inside the caller's transaction.
 * @param in           The loaded images input.
 * @param owner_column The owner's column in images ("fish_id" ...).
 * @param owner_id     The owner.
 * @param owner_label  How errors name the owner, e.g. "fish 3".
 * @return false after reporting an error.
 * @par Callers
 *      input.c: librefish_input_add_entity_json(),
 *      input.c: librefish_input_update_entity_json(),
 *      input.c: write_relations()
 */
bool librefish_images_write(sqlite3 *db, const librefish_images_input_t *in,
                            const char *owner_column, int owner_id,
                            const char *owner_label);

/**
 * @brief Frees the image data librefish_images_load() read.
 * @param in The images input (safe to call when nothing was loaded).
 * @par Callers
 *      input.c: input_free()
 */
void librefish_images_free(librefish_images_input_t *in);

/* ---- import.c: writing whole entries by their unique name ---- */

/** @brief What happened to one entry of an import or add. */
typedef enum {
    LIBREFISH_IMPORT_ADDED = 0, /**< the name was new */
    LIBREFISH_IMPORT_UNCHANGED, /**< it exists with the same data: skipped */
    LIBREFISH_IMPORT_CONFLICT, /**< it exists with other data (decided later) */
    LIBREFISH_IMPORT_OVERWRITTEN /**< it was replaced by exactly the file's data
                                  */
} librefish_import_outcome_t;

/** @brief One entry to write: a fish (e is NULL) or a shared entry. */
typedef struct {
    const librefish_entity_t *e; /**< the shared table, or NULL for fish */
    cJSON *json; /**< the entry, owned by the caller */
    const char *source; /**< the file it came from, for errors; or NULL */
    bool in_bundle; /**< it came from a bundle file */
    int id; /**< set: the entry's id */
    librefish_import_outcome_t outcome; /**< set: what happened */
    char differs[256]; /**< set for a conflict: the keys that differ */
    cJSON *similar; /**< a fish's "similar_species", held back and
                         written after every fish of the import */
} librefish_import_item_t;

/**
 * @brief Writes entries by their unique name, all or nothing, in one
 *        transaction: a new name is added, the same data is skipped, other
 *        data is overwritten only after one confirmation (or --force).
 * @param db         An open connection.
 * @param items      The entries; each one's outcome and id are set.
 * @param count      The number of entries.
 * @param force      true to overwrite without asking.
 * @param check_only true for --check: everything is checked and classified,
 *                   then rolled back.
 * @return true when everything was written (or checked); false after
 *         reporting an error (nothing is written).
 * @par Callers
 *      add.c: librefish_command_add(), import.c: run_import()
 */
bool librefish_import_items(sqlite3 *db, librefish_import_item_t *items,
                            int count, bool force, bool check_only);

/**
 * @brief The word for an outcome, for reports.
 * @param outcome The outcome.
 * @return "added", "unchanged", "conflict" or "overwrote".
 * @par Callers
 *      add.c: librefish_command_add(), import.c: report()
 */
const char *librefish_import_outcome_word(librefish_import_outcome_t outcome);

/**
 * @brief Removes "thumbnail", "primary_photo" and "photos" from an entry's
 *        JSON (an export without images).
 * @param object The entry, changed in place.
 * @par Callers
 *      common.c: add_bundle_entry(),
 *      common.c: librefish_common_build_bundle(),
 *      export.c: librefish_command_export()
 */
void librefish_common_drop_images(cJSON *object);

/**
 * @brief Asks before an --output file that exists is replaced. Only an
 *        existing regular file asks: a new path, "-" or a device
 *        (/dev/null) is written as is.
 * @param path  The output path.
 * @param force true to replace without asking.
 * @return true to go ahead.
 * @par Callers
 *      export.c: write_export(), template.c: librefish_command_template()
 */
bool librefish_common_confirm_overwrite_file(const char *path, bool force);

/* ---- Bundles: many fish and shared entries in one file ---- */

/**
 * @brief Tells whether a JSON object is a bundle: it has no fish names at
 *        the top, and has schema_version, "fish" or a shared table's plural.
 * @param root The parsed file.
 * @return true for a bundle.
 * @par Callers
 *      import.c: collect_items(), import.c: item_count()
 */
bool librefish_common_is_bundle(const cJSON *root);

/**
 * @brief Builds a bundle: {"schema_version", "families", "genera",
 *        "baits", "lures", "rods", "fish"}, the shared tables before the
 *        fish that use them.
 * @param db            An open connection.
 * @param fish_id       One fish with the full entries it links to, or -1
 *                      for the whole database.
 * @param include_image true to include image data.
 * @return A new object, or NULL when a query fails.
 * @par Callers
 *      export.c: librefish_command_export(),
 *      export.c: librefish_command_export_all()
 */
cJSON *librefish_common_build_bundle(sqlite3 *db, int fish_id,
                                     bool include_image);

/**
 * @brief After editing, removes the image fields the user left exactly as
 *        they were shown, so they are not written again.
 * @param current The entry as it was shown.
 * @param edited  The edited entry, changed in place.
 * @par Callers
 *      modify.c: librefish_command_modify()
 */
void librefish_common_drop_unchanged_images(const cJSON *current,
                                            cJSON *edited);
/**
 * @brief Tells whether the edited entry holds base64 image data that was
 *        not in the file as shown (the user changed raw image data).
 * @param current The entry as it was shown.
 * @param edited  The edited entry.
 * @return true when new raw image data is present.
 * @par Callers
 *      modify.c: librefish_command_modify()
 */
bool librefish_common_raw_image_edited(const cJSON *current,
                                       const cJSON *edited);

/**
 * @brief Parses text as one JSON object with at least one field (any
 *        entry, not only fish).
 * @param text   The text.
 * @param source Where it came from, for messages.
 * @return A new object, or NULL after reporting INVALID_VALUE (not JSON,
 *         not an object, or empty).
 * @par Callers
 *      common.c: librefish_common_read_fish_json(),
 *      common.c: librefish_common_read_input()
 */
cJSON *librefish_common_parse_fish_json(const char *text, const char *source);

/**
 * @brief Reads a file ("-" is standard input) and parses it as one JSON
 *        object.
 * @param path The file.
 * @return A new object, or NULL after reporting an error.
 * @par Callers
 *      common.c: librefish_common_read_input()
 */
cJSON *librefish_common_read_fish_json(const char *path);

/**
 * @brief Writes text to a temporary file, opens it in the editor
 *        (--editor, else $EDITOR), and reads the file back when the editor
 *        closes. The temporary file is in $TMPDIR (or the current directory
 *        when that fails).
 * @param editor_override The --editor program, or NULL.
 * @param initial_text    What the file starts with.
 * @param temp_path       Receives the temporary file's path ("" when none
 *                        was made); the caller removes the file on success.
 * @param temp_path_size  The size of @p temp_path.
 * @return The edited text, to free with free(), or NULL after reporting an
 *         error (no editor, cannot write, editor failed, cannot read).
 * @par Callers
 *      common.c: librefish_common_read_input()
 */
char *librefish_common_edit_text(const char *editor_override,
                                 const char *initial_text, char *temp_path,
                                 size_t temp_path_size);

#endif
