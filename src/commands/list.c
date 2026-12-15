/**
 * @file list.c
 * @brief 'librefish fish list': every fish, or the fish that match the
 *        --where filters, with the columns --fields picks.
 */

#include <errno.h>
#include <ctype.h>
#include "commands.h"

/** @brief Most --where filters one list takes. */
#define LIBREFISH_MAX_FILTERS 16

/**
 * @brief The --where values, collected by an argparse callback (argparse
 *        keeps only the last value of an option; the callback sees each).
 */
typedef struct {
    const char *values[LIBREFISH_MAX_FILTERS]; /**< each --where value (points
                                                  into argv) */
    int count; /**< how many were given */
    bool too_many; /**< more than LIBREFISH_MAX_FILTERS were given */
} where_list_t;

/**
 * @brief argparse callback for each --where: adds the value to the
 *        where_list_t passed in the option's data member.
 * @param self   The parser (unused).
 * @param option The --where option; option->value points at the latest
 *               value, option->data at the list.
 * @return 0 (keep parsing); a full list sets too_many instead of failing
 *         here, so the error can be reported after parsing.
 * @par Callers
 *      list.c: librefish_command_list()
 */
static int callback_where(struct argparse *self,
                          const struct argparse_option *option)
{
    (void)self;
    where_list_t *list = (where_list_t *)option->data;
    const char *value = *(const char **)option->value;

    if (list->count >= LIBREFISH_MAX_FILTERS) {
        list->too_many = true;
        return 0;
    }

    list->values[list->count] = value;
    list->count++;
    return 0;
}

/**
 * @brief Splits "field\<op\>value" at its first operator; the two-character
 *        operators (<=, >=, !=) are tried before the one-character ones.
 * @param text       The --where value.
 * @param field      Receives the field name.
 * @param field_size The size of @p field.
 * @param op         Receives the operator (3 bytes or more).
 * @param value      Receives a pointer into @p text, after the operator.
 * @return false when there is no operator or no field name.
 * @par Callers
 *      list.c: parse_where()
 */
static bool split_where(const char *text, char *field, size_t field_size,
                        char *op, const char **value)
{
    size_t at = strcspn(text, "<>=!");
    if (text[at] == '\0' || at == 0 || at >= field_size) return false;

    snprintf(field, field_size, "%.*s", (int)at, text);

    if (strncmp(text + at, "<=", 2) == 0 || strncmp(text + at, ">=", 2) == 0 ||
        strncmp(text + at, "!=", 2) == 0) {
        snprintf(op, 3, "%.2s", text + at);
        *value = text + at + 2;
    } else if (text[at] == '!') {
        return false;
    } else {
        snprintf(op, 3, "%c", text[at]);
        *value = text + at + 1;
    }

    return true;
}

/**
 * @brief Tells whether an operator is = or !=, the only ones allowed for
 *        text, word-list, month and link filters.
 * @param op The operator.
 * @return true for "=" or "!=".
 * @par Callers
 *      list.c: parse_where()
 */
static bool is_equality(const char *op)
{
    return strcmp(op, "=") == 0 || strcmp(op, "!=") == 0;
}

/**
 * @brief Reads one --where into a filter, checking the field, the operator
 *        and the value for the field's kind (number, word list, text,
 *        month, or a shared table such as lure=name).
 * @param db   An open connection (for the live schema).
 * @param text The --where value.
 * @param f    Receives the filter.
 * @return false after reporting what is wrong.
 * @par Callers
 *      list.c: librefish_command_list()
 */
static bool parse_where(sqlite3 *db, const char *text, librefish_filter_t *f)
{
    char field[64];
    const char *value = NULL;
    memset(f, 0, sizeof(*f));

    if (!split_where(text, field, sizeof(field), f->op, &value)) {
        librefish_error(LIBREFISH_ERROR_USAGE, "invalid --where: %s", text);
        librefish_error_hint(
            "write FIELD=VALUE, or for numbers FIELD>=VALUE (also <, <=, >, "
            "!=), e.g. --where diet=piscivore");
        return false;
    }

    if (value[0] == '\0') {
        librefish_error(LIBREFISH_ERROR_USAGE, "--where %s has no value", text);
        return false;
    }

    /* A shared table, by its noun or plural: the linked entry's name */
    const librefish_entity_t *e = librefish_db_entity_find(field);
    if (e != NULL) {
        if (!is_equality(f->op)) {
            librefish_error(LIBREFISH_ERROR_USAGE,
                            "--where %s: a %s is matched by name, with = or !=",
                            text, e->noun);
            return false;
        }

        f->kind = LIBREFISH_FILTER_LINKED;
        f->entity = e;
        f->text = value;
        return true;
    }

    if (strcmp(field, "active_months") == 0) {
        char *end = NULL;
        errno = 0;
        long month = strtol(value, &end, 10);
        if (*end != '\0' || errno != 0 || month < 1 || month > 12 ||
            !is_equality(f->op)) {
            librefish_error(LIBREFISH_ERROR_USAGE,
                            "--where %s: active_months takes one month number, "
                            "1-12, with = or !=",
                            text);
            return false;
        }

        f->kind = LIBREFISH_FILTER_MONTH;
        f->number = (double)month;
        return true;
    }

    if (!librefish_db_field_is_valid(db, field) ||
        strcmp(field, "family_id") == 0 || strcmp(field, "genus_id") == 0) {
        librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                        "invalid field name for --where: %s", field);
        librefish_error_hint(
            "a fish field, or lure, bait, rod, family, genus; '" PROGRAM_NAME
            " fish template' shows the fields");
        return false;
    }

    snprintf(f->column, sizeof(f->column), "%s", field);
    field_type_t type = librefish_db_field_type(db, field);

    if (type == FIELD_TYPE_INTEGER || type == FIELD_TYPE_REAL) {
        /* yes and no for the yes/no field */
        if (strcmp(field, "caught_from_land") == 0 &&
            (strcmp(value, "yes") == 0 || strcmp(value, "no") == 0)) {
            f->kind = LIBREFISH_FILTER_VALUE;
            f->number = strcmp(value, "yes") == 0 ? 1 : 0;
            return true;
        }

        char *end = NULL;
        errno = 0;
        f->number = strtod(value, &end);
        if (end == value || *end != '\0' || errno == ERANGE) {
            librefish_error(LIBREFISH_ERROR_INVALID_VALUE,
                            "--where %s: %s expects a number", text, field);
            return false;
        }

        f->kind = LIBREFISH_FILTER_VALUE;
        return true;
    }

    if (librefish_words_field_has_list(field)) {
        if (!is_equality(f->op)) {
            librefish_error(
                LIBREFISH_ERROR_USAGE,
                "--where %s: %s takes one of its words, with = or !=", text,
                field);
            return false;
        }

        if (!librefish_words_check(field, value)) return false;
        f->kind = LIBREFISH_FILTER_VALUE;
        f->text = value;
        return true;
    }

    /* Free text (structure, catching_techniques ...): holds the text */
    if (!is_equality(f->op)) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "--where %s: text is matched with = (contains) or != "
                        "(does not contain)",
                        text);
        return false;
    }

    f->kind = LIBREFISH_FILTER_CONTAINS;
    f->text = value;
    return true;
}

int librefish_command_list(const librefish_entity_t *table, int argc,
                           const char **argv, const char *db_path, bool force)
{
    (void)force;

    const bool is_fish = (table == NULL);
    const char *noun = is_fish ? "fish" : table->noun;

    const char *fields_csv = NULL;
    const char *where = NULL;
    where_list_t where_list;
    memset(&where_list, 0, sizeof(where_list));

    struct argparse_option options[] = {
        OPT_HELP(),
        OPT_STRING('f', "fields", &fields_csv, HELP_OPT_FIELDS, NULL, 0, 0),
        OPT_STRING('w', "where", &where, HELP_OPT_WHERE, callback_where,
                   (intptr_t)&where_list, 0),
        OPT_END(),
    };

    librefish_help_t help;
    librefish_help_prepare_verb(&help, "list", table);

    static const char *const fish_epilog =
        "\nExamples:\n"
        "  " PROGRAM_NAME " fish list\n"
        "  " PROGRAM_NAME " fish list --fields='common_name,description'\n"
        "  " PROGRAM_NAME " fish list --where water_type=freshwater\n"
        "  " PROGRAM_NAME
        " fish list --where diet=herbivore --where caught_from_land=yes\n"
        "  " PROGRAM_NAME " --json --include-null fish list "
        "--fields='id,common_name,active_months' --where active_months=6\n";

    char entry_epilog[256];
    snprintf(entry_epilog, sizeof(entry_epilog),
             "\nExamples:\n"
             "  " PROGRAM_NAME " %s list\n"
             "  " PROGRAM_NAME " %s list --fields 'id,name,description'\n",
             noun, noun);

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description,
                      is_fish ? fish_epilog : entry_epilog);
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        if (is_fish) {
            librefish_error_hint(
                "filters are given with --where, e.g. --where diet=piscivore");
        }

        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    if (where_list.count > 0 && !is_fish) {
        librefish_error(LIBREFISH_ERROR_USAGE, "--where is only for fish");
        librefish_error_hint("'" PROGRAM_NAME
                             " %s view <name>' lists the fish that use this %s",
                             noun, noun);
        return EXIT_FAILURE;
    }

    if (where_list.too_many) {
        librefish_error(LIBREFISH_ERROR_TOO_LARGE,
                        "too many --where filters (max %d)",
                        LIBREFISH_MAX_FILTERS);
        return EXIT_FAILURE;
    }

    if (!is_fish && !librefish_common_check_entity_fields(table, fields_csv)) {
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    cJSON *rows = NULL;

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    if (is_fish) {

        /* Functions in common (common.c) present their own error messages */
        if (!librefish_common_check_fields(db, fields_csv)) {
            goto cleanup;
        }

        librefish_filter_t filters[LIBREFISH_MAX_FILTERS];
        for (int i = 0; i < where_list.count; i++) {
            if (!parse_where(db, where_list.values[i], &filters[i])) {
                goto cleanup;
            }
        }

        rows = librefish_db_list(db, fields_csv, !output_include_null(),
                                 filters, where_list.count);
    } else {
        rows = librefish_db_entity_list(db, table, !output_include_null());
    }

    if (rows == NULL) {
        librefish_common_db_error(db, "failed to list %s",
                                  is_fish ? "fish" : table->plural);
        goto cleanup;
    }

    char columns[128];
    librefish_common_list_columns(table, columns, sizeof(columns));
    const char *shown = fields_csv != NULL ? fields_csv
                        : is_fish          ? NULL
                                           : columns;

    if (output_json_mode()) {
        output_json(rows);
    } else if (cJSON_GetArraySize(rows) == 0 && where_list.count > 0) {
        printty("no fish match\n", STYLE.dim);
    } else if (cJSON_GetArraySize(rows) == 0 && !is_fish) {
        printty("no %s in database\n", STYLE.dim, table->plural);
    } else {
        output_fish_list(rows, shown);
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_Delete(rows);
    return rc;
}

int librefish_command_list_all(int argc, const char **argv, const char *db_path)
{
    struct argparse_option options[] = {OPT_HELP(), OPT_END()};

    librefish_help_t help;
    librefish_help_prepare_command(&help, "list");

    struct argparse argparse;
    argparse_init(&argparse, options, help.usages, 0);
    argparse_describe(&argparse, help.description,
                      "\nExamples:\n"
                      "  " PROGRAM_NAME " list\n"
                      "  " PROGRAM_NAME " --json list\n");
    int remaining = argparse_parse(&argparse, argc, argv);
    if (remaining > 0) {
        librefish_error(LIBREFISH_ERROR_USAGE,
                        "unexpected argument provided: %s", argv[0]);
        librefish_common_usage(&argparse);
        return EXIT_FAILURE;
    }

    int rc = EXIT_FAILURE;
    bool skip_null = !output_include_null();
    cJSON *fish = NULL;
    cJSON *all = cJSON_CreateObject();

    sqlite3 *db = librefish_common_open_db(db_path, LIBREFISH_OPEN_READ);
    if (db == NULL) goto cleanup;

    fish = librefish_db_list(db, "id,common_name,scientific_name", skip_null,
                             NULL, 0);

    if (all == NULL || fish == NULL) {
        librefish_common_db_error(db, "failed to list entries");
        goto cleanup;
    }

    cJSON_AddItemToObject(all, "fish", fish);

    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        cJSON *rows = librefish_db_entity_list(db, e, skip_null);
        if (rows == NULL) {
            librefish_common_db_error(db, "failed to list %s", e->plural);
            cJSON_Delete(rows);
            goto cleanup;
        }

        cJSON_AddItemToObject(all, e->plural, rows);
    }

    if (output_json_mode()) {
        output_json(all);
    } else {
        librefish_common_print_section(NULL, fish, true);

        for (int i = 0; i < librefish_db_entity_count(); i++) {
            const librefish_entity_t *e = librefish_db_entity_at(i);
            librefish_common_print_section(
                e, cJSON_GetObjectItemCaseSensitive(all, e->plural), false);
        }
    }

    rc = EXIT_SUCCESS;

cleanup:
    librefish_db_close(db);
    cJSON_Delete(all);
    return rc;
}
