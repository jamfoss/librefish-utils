/**
 * @file common.c
 * @brief Steps shared by several commands: opening the database, finding a
 *        fish, reporting database and file failures, confirming, and
 *        reporting a successful write. Every function here is a wrapper for
 *        calling functions from db.c and util.c.
 *
 * Every function here that can fail reports its own error first (see
 * error.h), except librefish_common_db_status(), which is a pure query.
 */
#include <errno.h>
#include <stdarg.h>
#include <sys/stat.h>
#include <ctype.h>
#include "commands.h"

/*
 * -------- Database --------
 */

/**
 * @brief Refuses a file that is not a LibreFish database, or one with a
 *        different table layout (every query would fail on it, or worse,
 *        half work).
 * @param db   The open connection.
 * @param path The file, for messages.
 * @return false after reporting an error (a newer layout, an older one, or
 *         not a LibreFish database at all).
 * @par Callers
 *      common.c: librefish_common_open_db()
 */
static bool check_schema_version(sqlite3 *db, const char *path)
{
    int version = librefish_db_schema_version(db);

    if (version <= 0) {
        librefish_error(LIBREFISH_ERROR_DATABASE,
                        "not a valid " SOFTWARE_NAME " database: %s", path);
        librefish_error_hint("create one with '" PROGRAM_NAME
                             " -p %s init', or check the path",
                             path);
        return false;
    }

    if (version > LIBREFISH_SCHEMA_VERSION) {
        librefish_error(
            LIBREFISH_ERROR_DATABASE,
            "%s uses table layout (schema) %d, but this " PROGRAM_NAME
            " uses %d",
            path, version, LIBREFISH_SCHEMA_VERSION);
        librefish_error_hint("update " PROGRAM_NAME " to use this database");
        return false;
    }

    if (version < LIBREFISH_SCHEMA_VERSION) {
        librefish_error(
            LIBREFISH_ERROR_DATABASE,
            "%s uses the older table layout (schema) %d, but this " PROGRAM_NAME
            " uses %d",
            path, version, LIBREFISH_SCHEMA_VERSION);
        librefish_error_hint(
            "export it with using the version of " PROGRAM_NAME
            " that generated it, then import the bundle into a database");
        return false;
    }

    return true;
}

sqlite3 *librefish_common_open_db(const char *path, librefish_open_mode_t mode)
{
    bool create = mode == LIBREFISH_OPEN_CREATE;

    if (path == NULL || path[0] == '\0') {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "no database file path specified");
        librefish_error_hint(
            "pass one with -p | --path, or set LIBREFISH_DB_PATH");
        return NULL;
    }

    if (!create && !librefish_db_file_exists(path)) {
        librefish_error(
            LIBREFISH_ERROR_FILE_NOT_FOUND,
            "database file does not exist or cannot be opened for read: %s",
            path);
        librefish_error_hint(
            "create a new database with: '" PROGRAM_NAME " -p %s init'", path);
        return NULL;
    }

    sqlite3 *db = librefish_db_open(path, create, mode == LIBREFISH_OPEN_READ);
    if (db == NULL) {
        librefish_error(LIBREFISH_ERROR_DATABASE, "cannot open database: %s",
                        path);
        librefish_error_hint(
            "re-run with --debug to see an accurate reason code");
        return NULL;
    }

    if ((mode == LIBREFISH_OPEN_READ || mode == LIBREFISH_OPEN_WRITE) &&
        !check_schema_version(db, path)) {
        librefish_db_close(db);
        return NULL;
    }

    printty_debug("opened database: %s\n", path);
    return db;
}

librefish_error_status_t librefish_common_db_status(sqlite3 *db)
{
    if (db == NULL) return LIBREFISH_ERROR_INTERNAL;

    int code = sqlite3_extended_errcode(db);
    printty_debug("last SQLite result: %d (%s)\n", code, sqlite3_errmsg(db));

    /* The extended code says exactly what happened with SQLite */
    switch (code) {
    case SQLITE_OK:
    case SQLITE_ROW:
    case SQLITE_DONE:
        return LIBREFISH_OK;
    case SQLITE_CONSTRAINT_UNIQUE:
    case SQLITE_CONSTRAINT_PRIMARYKEY:
        return LIBREFISH_ERROR_DUPLICATE;
    case SQLITE_CONSTRAINT_CHECK:
    case SQLITE_CONSTRAINT_NOTNULL:
    case SQLITE_CONSTRAINT_FOREIGNKEY:
        return LIBREFISH_ERROR_INVALID_VALUE;
    default:
        break;
    }

    /* SQLite's low 8 bits are the general category (the primary code) */
    switch (code & 0xff) {
    case SQLITE_NOMEM:
        return LIBREFISH_ERROR_NO_MEMORY;
    case SQLITE_READONLY:
    case SQLITE_PERM:
        return LIBREFISH_ERROR_PERMISSION;
    case SQLITE_IOERR:
    case SQLITE_FULL:
        return LIBREFISH_ERROR_FILE_IO;
    default:
        return LIBREFISH_ERROR_DATABASE;
    }
}

/*
 * -------- Input, validation and parsing --------
 */

int librefish_common_resolve_fish(sqlite3 *db, const char *ident)
{
    int fish_id = librefish_db_resolve_fish_id(db, ident);
    if (fish_id >= 0) {
        printty_debug("resolved '%s' to fish %i\n", ident, fish_id);
        return fish_id;
    }

    /* A -1 means either no row or the query failed, both on the SQLite end.
     * Only the second (query failed) is an actual database error. */
    if (librefish_common_db_status(db) == LIBREFISH_OK) {
        librefish_error(LIBREFISH_ERROR_NOT_FOUND,
                        "no fish matching identifier '%s'", ident);
    } else {
        librefish_common_db_error(db, "failed to look up fish '%s'", ident);
    }

    return -1;
}

/* Finds the entry a target names (an id or a name), reporting an error
 * when there is none */
int librefish_common_resolve_target(sqlite3 *db,
                                    const librefish_entity_t *table,
                                    const char *ident)
{
    if (table == NULL) return librefish_common_resolve_fish(db, ident);

    int id = librefish_db_entity_find_id(db, table, ident);
    if (id >= 0) return id;

    /* -1 is either considered no such entry found or the lookup failed,
     * only the second is a database error */
    if (librefish_common_db_status(db) == LIBREFISH_OK) {
        librefish_error(LIBREFISH_ERROR_NOT_FOUND, "no %s matching '%s'",
                        table->noun, ident);
        librefish_error_hint("'" PROGRAM_NAME " %s list' lists them",
                             table->noun);
    } else {
        librefish_common_db_error(db, "failed to look up %s '%s'", table->noun,
                                  ident);
    }

    return -1;
}

/* The verbs that take exactly one target check it the same way */
bool librefish_common_one_target(struct argparse *argparse, int remaining,
                                 const char **argv, const char *noun)
{
    if (remaining < 1) {
        librefish_error(LIBREFISH_ERROR_USAGE, "no %s id or name provided",
                        noun);
        librefish_common_usage(argparse);
        return false;
    }

    if (remaining > 1) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[1]);
        librefish_error_hint(
            "use quotes for entries and data that contain spaces");
        librefish_common_usage(argparse);
        return false;
    }

    return true;
}

bool librefish_common_check_entity_fields(const librefish_entity_t *table,
                                          const char *csv)
{
    if (csv == NULL) return true;

    char copy[512];
    int n = snprintf(copy, sizeof(copy), "%s", csv);
    if (n < 0 || (size_t)n >= sizeof(copy)) {
        librefish_error(
            LIBREFISH_ERROR_TOO_LARGE,
            "option flag list for --fields is too long (max %zu characters)",
            sizeof(copy) - 1);
        return false;
    }

    int names = 0;
    for (char *name = strtok(copy, ","); name != NULL;
         name = strtok(NULL, ",")) {
        if (strcmp(name, "id") != 0 && strcmp(name, "name") != 0 &&
            librefish_db_entity_field_type(table, name) == FIELD_TYPE_UNKNOWN) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "invalid field name for option flag --fields: %s",
                            name);
            librefish_error_hint(
                "use '" PROGRAM_NAME
                " %s template' to display all available fields",
                table->noun);
            return false;
        }

        names++;
    }

    if (names == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "option flag list for --fields is empty");
        librefish_error_hint("provide a comma-separated string of field names, "
                             "for example: --fields 'id,name'");
        return false;
    }

    return true;
}

/* Reads the JSON to apply, from --from or from the editor. The editor
 * starts from @p initial; an unchanged file sets *unchanged */
cJSON *librefish_common_read_input(const char *from_path, const char *editor,
                                   const cJSON *initial, bool *unchanged,
                                   char *temp_path, size_t temp_path_size)
{
    *unchanged = false;
    temp_path[0] = '\0';

    if (from_path != NULL) return librefish_common_read_fish_json(from_path);

    char *initial_text = cJSON_Print(initial);
    if (initial_text == NULL) {
        librefish_error(LIBREFISH_ERROR_NO_MEMORY,
                        "failed to build the text to edit");
        return NULL;
    }

    char *edited_text = librefish_common_edit_text(editor, initial_text,
                                                   temp_path, temp_path_size);
    cJSON *root = NULL;

    if (edited_text != NULL) {
        root = librefish_common_parse_fish_json(edited_text, temp_path);
        if (root != NULL && cJSON_Compare(initial, root, true)) {
            cJSON_Delete(root);
            root = NULL;
            *unchanged = true;
        }
    }

    free(edited_text);
    cJSON_free(initial_text);
    return root;
}

void librefish_common_report_target_written(const librefish_entity_t *table,
                                            const char *action, int id)
{
    if (table == NULL) {
        librefish_common_report_written(action, id);
    } else {
        librefish_common_report_entity_written(action, table->noun, id);
    }
}

void librefish_common_list_columns(const librefish_entity_t *table, char *out,
                                   size_t out_size)
{
    if (table == NULL) {
        /* default list fields */
        snprintf(out, out_size, "id,common_name,scientific_name");
    } else if (table->field_count > 0 &&
               librefish_words_field_has_list(table->fields[0].name)) {
        snprintf(out, out_size, "id,name,%s", table->fields[0].name);
    } else {
        snprintf(out, out_size, "id,name");
    }
}

/* Builds the title and columns from the table itself, callers pass less */
void librefish_common_print_section(const librefish_entity_t *table,
                                    const cJSON *rows, bool first)
{
    /* The title is the plural with a capital: "families" -> "Families" */
    char title[32];
    snprintf(title, sizeof(title), "%s",
             table == NULL ? "fish" : table->plural);
    title[0] = (char)toupper((unsigned char)title[0]);

    printty("%s%s", STYLE.heading, first ? "" : "\n", title);
    printty(" (%d)\n", STYLE.dim, cJSON_GetArraySize(rows));

    if (cJSON_GetArraySize(rows) == 0) {
        printty("  none\n", STYLE.dim);
        return;
    }

    char columns[128];
    librefish_common_list_columns(table, columns, sizeof(columns));
    output_fish_list(rows, columns);
}

bool librefish_common_check_fields(sqlite3 *db, const char *csv)
{
    if (csv == NULL || strcmp(csv, "all") == 0) return true;

    /* strtok writes into the string it splits, we split a copy */
    char copy[1024];
    int n = snprintf(copy, sizeof(copy), "%s", csv);
    if (n < 0 || (size_t)n >= sizeof(copy)) {
        librefish_error(
            LIBREFISH_ERROR_TOO_LARGE,
            "option flag list for --fields is too long (max %zu characters)",
            sizeof(copy) - 1);
        return false;
    }

    int names = 0;
    for (char *name = strtok(copy, ","); name != NULL;
         name = strtok(NULL, ",")) {
        if (!librefish_db_list_field_is_valid(db, name)) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "invalid field name for --fields: %s", name);
            librefish_error_hint(
                "use --help-more to list the available fields");
            return false;
        }

        names++;
    }

    if (names == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "option flag list for --fields is empty");
        librefish_error_hint("provide a comma-separated string of field names, "
                             "for example: --fields 'id,common_name'");
        return false;
    }

    return true;
}

cJSON *librefish_common_parse_fish_json(const char *text, const char *source)
{
    cJSON *root = cJSON_Parse(text);
    if (root == NULL || !cJSON_IsObject(root)) {
        cJSON_Delete(root);
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "not a valid JSON object: %s", source);
        /* This was printing duplicate hints in the 'import' subcommand
        librefish_error_hint("use the 'template' command to generate a valid
        JSON form");
        */
        return NULL;
    }

    if (root->child == NULL) {
        cJSON_Delete(root);
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "file contains no fields: %s", source);
        return NULL;
    }

    return root;
}

cJSON *librefish_common_read_fish_json(const char *path)
{
    bool from_stdin = strcmp(path, "-") == 0;
    char *text = from_stdin ? librefish_util_read_text_stdin()
                            : librefish_util_read_text_file(path);

    if (text == NULL) {
        int saved_errno = errno;
        librefish_common_file_error(saved_errno, "cannot read %s",
                                    from_stdin ? "standard input" : path);
        return NULL;
    }

    /* cJSON copies every string it parses, so the text can go right away */
    cJSON *root = librefish_common_parse_fish_json(
        text, from_stdin ? "standard input" : path);
    free(text);
    return root;
}

/*
 * -------- Output handling and reporting --------
 */

/* When in JSON mode (--json), we don't want to display non-JSON data, so
 * we wrap argparse's usage output dependent on what was specified. */
void librefish_common_usage(struct argparse *argparse)
{
    if (!output_json_mode()) argparse_usage(argparse);
}

void librefish_common_report_written(const char *action, int fish_id)
{
    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", action);
        cJSON_AddNumberToObject(result, "id", fish_id);
        output_json(result);
        cJSON_Delete(result);
        return;
    }

    printty("%s %s fish entry: %d\n", STYLE.success,
            style_glyph(STYLE.ok, stdout), action, fish_id);
}

void librefish_common_report_written_from_file(const char *action, int fish_id,
                                               const char *path)
{
    if (path == NULL) path = "unknown";

    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", action);
        cJSON_AddNumberToObject(result, "id", fish_id);
        cJSON_AddStringToObject(result, "file_path", path);
        output_json(result);
        cJSON_Delete(result);
        return;
    }

    printty("%s %s fish entry %d from file: %s\n", STYLE.success,
            style_glyph(STYLE.ok, stdout), action, fish_id, path);
}

void librefish_common_report_unchanged(void)
{
    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", "unchanged");
        output_json(result);
        cJSON_Delete(result);
        return;
    }

    printty("%s no changes made\n", STYLE.success,
            style_glyph(STYLE.ok, stdout));
}

/*
 * -------- Error handling and confirmation --------
 */

void librefish_common_db_error(sqlite3 *db, const char *fmt, ...)
{
    /* Read SQLite's reason first, anything else that is done with the
     * handle replaces it */
    librefish_error_status_t st = librefish_common_db_status(db);
    if (st == LIBREFISH_OK) st = LIBREFISH_ERROR_DATABASE;

    /* Build the caller's context, then report "<context>: <reason>", only
     * a busy database gets its own special handling and wording */
    char context[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(context, sizeof(context), fmt, args);
    va_end(args);

    int primary = sqlite3_extended_errcode(db) & 0xff;
    if (primary == SQLITE_BUSY || primary == SQLITE_LOCKED) {
        librefish_error(st, "%s: the database is busy", context);
        librefish_error_hint(
            "another program is using the database, try again in a moment...");
        return;
    }

    librefish_error(st, "%s: %s", context, librefish_error_message(st));
    if (st == LIBREFISH_ERROR_PERMISSION) {
        librefish_error_hint("database file or its directory cannot be written "
                             "to in read-only state");
    }
}

void librefish_common_file_error(int saved_errno, const char *fmt, ...)
{
    /* Similar to function definition above */
    char context[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(context, sizeof(context), fmt, args);
    va_end(args);

    librefish_error_status_t st = librefish_error_from_errno(saved_errno);
    librefish_error(st, "%s: %s", context, librefish_error_message(st));
}

bool librefish_common_confirm(const char *prompt, bool force)
{
    if (force) return true;

    /* For backend handling such as API calls, we want --json and --force
     * to appropriately bypass the prompt and display a JSON-formatted
     * error message */
    if (output_json_mode()) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "this operation requires confirmation, which JSON mode "
                        "will not ask for");
        librefish_error_hint(
            "use --force flag to bypass all warnings and prompts");
        return false;
    }

    return style_prompt(prompt, false);
}

/*
 * -------- Operations and processes --------
 */

char *librefish_common_edit_text(const char *editor_override,
                                 const char *initial_text, char *temp_path,
                                 size_t temp_path_size)
{
    temp_path[0] = '\0'; /* prevent caller from pointing at nonexistent file */

    const char *editor = editor_override;
    if (editor == NULL || editor[0] == '\0') editor = getenv("EDITOR");

    if (editor == NULL || editor[0] == '\0') {
        librefish_error(LIBREFISH_ERROR_USAGE, "no editor available");
        librefish_error_hint(
            "specify an editor using the --editor flag, or set EDITOR");
        return NULL;
    }

    int write_errno = 0;
    bool wrote = false;

    for (int attempt = 0; attempt < 2 && !wrote; attempt++) {
        bool use_cwd = attempt == 1;

        if (!librefish_util_get_temp_file_path(temp_path, temp_path_size,
                                               use_cwd)) {
            continue;
        }

        wrote = librefish_util_write_string_to_file(temp_path, initial_text);
        if (!wrote) write_errno = errno;
    }

    if (!wrote) {
        temp_path[0] = '\0';
        librefish_common_file_error(
            write_errno, "cannot create a temporary file for editing");
        return NULL;
    }

    if (!librefish_util_launch_editor(editor, temp_path)) {
        librefish_error(LIBREFISH_ERROR_EDITOR,
                        "editor '%s' was not found or failed for editing",
                        editor);
        return NULL;
    }

    char *edited_text = librefish_util_read_text_file(temp_path);
    if (edited_text == NULL) {
        int saved_errno = errno;
        librefish_common_file_error(saved_errno, "cannot read edited file %s",
                                    temp_path);
        return NULL;
    }

    return edited_text;
}

/*
 * -------- Shared by the input steps --------
 */

bool librefish_common_check_text(const char *key, const char *value)
{
    if (value[0] == '\0') {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "empty value for field: %s", key);
        return false;
    }

    if (strlen(value) > LIBREFISH_TEXT_MAX) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "value for field '%s' is too long (%zu bytes, max %d)",
                        key, strlen(value), LIBREFISH_TEXT_MAX);
        return false;
    }

    if (!sanitty_utf8_valid(value)) {
        librefish_error(
            LIBREFISH_ERROR_INVALID_VALUE,
            "invalid or unacceptable characters passed for key '%s'", key);
        return false;
    }

    /* Check whether there are CONTROL chars passed to the input, control
     * characters are all under the range of hex 0x20. Include exceptions
     * for newlines, tabs, and return carriage. */
    size_t i = 0;
    bool has_badchar = false;

    while (value[i] != '\0') {
        unsigned char c = (unsigned char)value[i];

        if (c < 0x20) {
            /* newlines, tabs, carriage return */
            if (c == 0x09 || c == 0x0A || c == 0x0D) {
                i++;
                continue;
            }

            has_badchar = true;
        }

        /* C0 */
        if (c == 0xC2) {
            /* This is safe to look ahead because if value[i] is \\0 then
             * it falls outside of the range anyways */
            unsigned char next = (unsigned char)value[i + 1];
            if (next >= 0x80 && next <= 0x9F) has_badchar = true;
        }

        /* DEL character */
        if (c == 0x7F) has_badchar = true;

        if (has_badchar) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "invalid character passed for key '%s'", key);
            librefish_error_hint("a control character was provided, only pass "
                                 "UTF-8 characters as input");
            return false;
        }

        i++;
    }

    return true;
}

bool librefish_common_is_bundle(const cJSON *root)
{
    /* A fish always has its names; a bundle never has them at the top.
     * Then any bundle key makes it one, so a bundle with a broken list
     * gets a bundle error, not a fish one */
    if (!cJSON_IsObject(root)) return false;
    if (cJSON_GetObjectItemCaseSensitive(root, "scientific_name") != NULL ||
        cJSON_GetObjectItemCaseSensitive(root, "common_name") != NULL) {
        return false;
    }

    if (cJSON_GetObjectItemCaseSensitive(root, "schema_version") != NULL ||
        cJSON_GetObjectItemCaseSensitive(root, "fish") != NULL) {
        return true;
    }

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        if (cJSON_GetObjectItemCaseSensitive(root, e->plural) != NULL)
            return true;
    }

    return false;
}

/*
 * -------- The editor: images shown and edited as JSON --------
 */

/* The keys of a JSON object that hold images */
/** @brief The image fields of an entry's JSON. */
static const char *const IMAGE_KEYS[] = {"thumbnail", "primary_photo",
                                         "photos"};

/** @brief The number of IMAGE_KEYS. */
#define IMAGE_KEY_COUNT (sizeof(IMAGE_KEYS) / sizeof(IMAGE_KEYS[0]))

/* Leaves out every image value that came back from the editor exactly as
 * it was shown. A missing key is untouched, so a kept image is never
 * decoded or written again. Using cJSON_Compare() to compare the entire
 * JSON object (values, not just the raw images) and verify that any
 * data that matches the prior data exactly is dropped/left untouched. */
void librefish_common_drop_unchanged_images(const cJSON *current, cJSON *edited)
{
    for (size_t i = 0; i < IMAGE_KEY_COUNT; i++) {
        const cJSON *before =
            cJSON_GetObjectItemCaseSensitive(current, IMAGE_KEYS[i]);
        const cJSON *after =
            cJSON_GetObjectItemCaseSensitive(edited, IMAGE_KEYS[i]);

        if (before != NULL && after != NULL &&
            cJSON_Compare(before, after, true)) {
            cJSON_DeleteItemFromObjectCaseSensitive(edited, IMAGE_KEYS[i]);
        }
    }
}

/* true when @p value (an image object, or the photos list) holds base64
 * data that was not in the file as it was shown. Since images are either
 * only one image object (thumbnail, primary_photo in the fish table) or
 * a list of photos (secondary photos in the photos table), we recursively
 * iterate through the amount provided if it is a list. Recursion only
 * every goes one level deep. */
/**
 * @brief Tells whether an image value (one image object, or the photos
 *        list) holds base64 data that was not in the file as it was shown,
 *        i.e. raw image data the user changed in the editor.
 * @param value   The edited value.
 * @param current The value as it was shown.
 * @return true when new base64 data is present.
 * @par Callers
 *      common.c: librefish_common_raw_image_edited()
 */
static bool has_new_base64(const cJSON *value, const cJSON *current)
{
    if (cJSON_IsArray(value)) {
        const cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, value)
        {
            if (has_new_base64(entry, current)) return true;
        }

        return false;
    }

    const cJSON *data = cJSON_GetObjectItemCaseSensitive(value, "base64");
    if (!cJSON_IsObject(value) || !cJSON_IsString(data)) return false;

    /* Check if this exact data shown in any image slot already */
    for (size_t i = 0; i < IMAGE_KEY_COUNT; i++) {
        const cJSON *shown =
            cJSON_GetObjectItemCaseSensitive(current, IMAGE_KEYS[i]);
        const cJSON *one = NULL;

        if (cJSON_IsObject(shown)) {
            one = cJSON_GetObjectItemCaseSensitive(shown, "base64");
            if (cJSON_IsString(one) &&
                strcmp(one->valuestring, data->valuestring) == 0) {
                return false;
            }
        }

        if (cJSON_IsArray(shown)) {
            const cJSON *photo = NULL;
            cJSON_ArrayForEach(photo, shown)
            {
                one = cJSON_GetObjectItemCaseSensitive(photo, "base64");
                if (cJSON_IsString(one) &&
                    strcmp(one->valuestring, data->valuestring) == 0) {
                    return false;
                }
            }
        }
    }

    return true;
}

/* true when the user typed or changed raw image data (base64) by hand */
bool librefish_common_raw_image_edited(const cJSON *current,
                                       const cJSON *edited)
{
    for (size_t i = 0; i < IMAGE_KEY_COUNT; i++) {
        const cJSON *value =
            cJSON_GetObjectItemCaseSensitive(edited, IMAGE_KEYS[i]);
        if (value != NULL && has_new_base64(value, current)) return true;
    }

    return false;
}

void librefish_common_report_entity_written(const char *action,
                                            const char *noun, int id)
{
    if (output_json_mode()) {
        cJSON *result = cJSON_CreateObject();
        cJSON_AddStringToObject(result, "result", action);
        cJSON_AddStringToObject(result, "type", noun);
        cJSON_AddNumberToObject(result, "id", id);
        output_json(result);
        cJSON_Delete(result);
        return;
    }

    printty("%s %s %s: %d\n", STYLE.success, style_glyph(STYLE.ok, stdout),
            action, noun, id);
}

void librefish_common_drop_images(cJSON *object)
{
    cJSON_DeleteItemFromObjectCaseSensitive(object, "thumbnail");
    cJSON_DeleteItemFromObjectCaseSensitive(object, "primary_photo");
    cJSON_DeleteItemFromObjectCaseSensitive(object, "photos");
}

bool librefish_common_confirm_overwrite_file(const char *path, bool force)
{
    /* Only a regular file that exists holds anything to lose: a new path,
     * standard output ('-') or a device such as /dev/null is written as is */
    struct stat info;
    if (strcmp(path, "-") == 0 || stat(path, &info) != 0 ||
        !S_ISREG(info.st_mode)) {
        return true;
    }

    char prompt[600];
    snprintf(prompt, sizeof(prompt), "'%.500s' exists already; replace it?",
             path);
    return librefish_common_confirm(prompt, force);
}

/*
 * -------- Bundles --------
 */

/**
 * @brief Adds the full JSON of one shared entry to a bundle list, once (an
 *        entry already in the list is skipped).
 * @param db            An open connection.
 * @param e             The table.
 * @param id            The entry.
 * @param list          The bundle's list for that table.
 * @param include_image true to include image data.
 * @return false when the entry cannot be read.
 * @par Callers
 *      common.c: add_linked_entries(),
 *      common.c: librefish_common_build_bundle()
 */
static bool add_bundle_entry(sqlite3 *db, const librefish_entity_t *e, int id,
                             cJSON *list, bool include_image)
{
    cJSON *entry = librefish_db_entity_get(db, e, id, true, include_image);
    if (entry == NULL) return false;
    if (!include_image) librefish_common_drop_images(entry);

    /* A fish file can name the same lure twice; a bundle lists it once */
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(entry, "name");
    const cJSON *seen = NULL;
    cJSON_ArrayForEach(seen, list)
    {
        const cJSON *other = cJSON_GetObjectItemCaseSensitive(seen, "name");
        if (cJSON_IsString(name) && cJSON_IsString(other) &&
            strcmp(name->valuestring, other->valuestring) == 0) {
            cJSON_Delete(entry);
            return true;
        }
    }

    cJSON_AddItemToArray(list, entry);
    return true;
}

/**
 * @brief Adds every entry a fish names under e->fish_key (one name, or a
 *        list of names) to a bundle list.
 * @param db            An open connection.
 * @param e             The table.
 * @param fish          The fish's JSON.
 * @param list          The bundle's list for that table.
 * @param include_image true to include image data.
 * @return false when an entry cannot be read.
 * @par Callers
 *      common.c: librefish_common_build_bundle()
 */
static bool add_linked_entries(sqlite3 *db, const librefish_entity_t *e,
                               const cJSON *fish, cJSON *list,
                               bool include_image)
{
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(fish, e->fish_key);
    const cJSON *one = NULL;

    if (cJSON_IsString(value)) {
        int id = librefish_db_entity_find_id(db, e, value->valuestring);
        return id < 0 || add_bundle_entry(db, e, id, list, include_image);
    }

    cJSON_ArrayForEach(one, value)
    {
        if (!cJSON_IsString(one)) continue;
        int id = librefish_db_entity_find_id(db, e, one->valuestring);
        if (id >= 0 && !add_bundle_entry(db, e, id, list, include_image)) {
            return false;
        }
    }

    return true;
}

cJSON *librefish_common_build_bundle(sqlite3 *db, int fish_id,
                                     bool include_image)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *fish_list = NULL;
    cJSON *ids = NULL;
    if (root == NULL) return NULL;

    /* The table layout the file was written with, so a later version of
     * the program knows how to read it */
    cJSON_AddNumberToObject(root, "schema_version", LIBREFISH_SCHEMA_VERSION);

    /* The fish first, so one fish's links are known; they are moved to the
     * end of the object afterward */
    fish_list = cJSON_CreateArray();
    if (fish_list == NULL) goto fail;

    if (fish_id >= 0) {
        cJSON *fish = librefish_db_get_fish(db, fish_id, true, include_image);
        if (fish == NULL) goto fail;
        if (!include_image) librefish_common_drop_images(fish);
        cJSON_AddItemToArray(fish_list, fish);
    } else {
        ids = librefish_db_list(db, "id", true, NULL, 0);
        if (ids == NULL) goto fail;

        const cJSON *row = NULL;
        cJSON_ArrayForEach(row, ids)
        {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(row, "id");
            cJSON *fish = cJSON_IsNumber(id)
                              ? librefish_db_get_fish(db, id->valueint, true,
                                                      include_image)
                              : NULL;
            if (fish == NULL) goto fail;
            if (!include_image) librefish_common_drop_images(fish);
            cJSON_AddItemToArray(fish_list, fish);
        }
    }

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        cJSON *list = cJSON_AddArrayToObject(root, e->plural);
        if (list == NULL) goto fail;

        if (fish_id >= 0) {
            if (!add_linked_entries(db, e, cJSON_GetArrayItem(fish_list, 0),
                                    list, include_image)) {
                goto fail;
            }

            continue;
        }

        cJSON *rows = librefish_db_entity_list(db, e, true);
        if (rows == NULL) goto fail;

        const cJSON *row = NULL;
        bool ok = true;
        cJSON_ArrayForEach(row, rows)
        {
            const cJSON *id = cJSON_GetObjectItemCaseSensitive(row, "id");
            if (!cJSON_IsNumber(id) ||
                !add_bundle_entry(db, e, id->valueint, list, include_image)) {
                ok = false;
                break;
            }
        }

        cJSON_Delete(rows);
        if (!ok) goto fail;
    }

    cJSON_AddItemToObject(root, "fish", fish_list);
    cJSON_Delete(ids);
    return root;

fail:
    cJSON_Delete(fish_list);
    cJSON_Delete(ids);
    cJSON_Delete(root);
    return NULL;
}
