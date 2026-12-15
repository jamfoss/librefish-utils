/**
 * @file output.h
 * @brief Turns the JSON the database layer returns into output: formatted
 *        JSON with --json, or styled, aligned text for people.
 *
 * Each function prints one shape of data. Text from the database reaches
 * the terminal only through the sanitty library's printty(), which removes
 * control and escape characters, so stored text cannot move the cursor,
 * change colors or otherwise take over the terminal.
 *
 * The run's output settings (--json, --include-null, --units) are kept
 * here; main() sets them once, right after parsing the global options.
 */
#ifndef LIBREFISH_OUTPUT_H
#define LIBREFISH_OUTPUT_H

#include <stdbool.h>
#include "../vendor/cJSON.h"

/** @brief How measurements are shown (--units, or LIBREFISH_UNITS). */
typedef enum {
    OUTPUT_UNITS_METRIC = 0, /**< stored metric values (the default) */
    OUTPUT_UNITS_IMPERIAL, /**< converted to imperial */
    OUTPUT_UNITS_BOTH /**< "metric | imperial" */
} output_unit_t;

/**
 * @brief Prints any JSON value as formatted JSON text on stdout, unfiltered,
 *        for programs to read.
 * @param item The value to print.
 * @return true on success, false when the text could not be built (out of
 *         memory).
 * @par Callers
 *      19 functions in 13 files: check.c, common.c, error.c, export.c,
 *      help.c, help_more.c, import.c, init.c, list.c, meta.c, search.c,
 *      template.c, view.c
 */
bool output_json(const cJSON *item);

/**
 * @brief Prints rows as aligned columns with a header line, one row per
 *        line; cells are cut at 40 bytes with "...".
 *
 * Used for every list and search, not only fish.
 *
 * @param fish        A JSON array of row objects.
 * @param columns_csv The columns to show, comma-separated (at most 64), or
 *                    NULL for id, common_name and scientific_name.
 * @par Callers
 *      common.c: librefish_common_print_section(),
 *      list.c: librefish_command_list(),
 *      search.c: librefish_command_search()
 */
void output_fish_list(const cJSON *fish, const char *columns_csv);

/**
 * @brief Prints one fish in full: a "Common name  (Scientific name)"
 *        heading, then one aligned line per field, empty fields left out
 *        unless --include-null.
 * @param fish One fish object; NULL prints nothing.
 * @par Callers
 *      delete.c: librefish_command_delete(),
 *      view.c: librefish_command_view()
 */
void output_fish_detail(const cJSON *fish);

/**
 * @brief Prints one entry of a shared table (rod, lure, bait, family,
 *        genus) in full, like output_fish_detail(), under a "name  (noun)"
 *        heading.
 * @param entry The entry's object; NULL prints nothing.
 * @param noun  What the entry is, e.g. "lure", or a heading such as
 *              "rod 2".
 * @par Callers
 *      delete.c: librefish_command_delete(),
 *      view.c: librefish_command_view()
 */
void output_entity_detail(const cJSON *entry, const char *noun);

/**
 * @brief Prints word lists with their meanings (--help-more fields): one
 *        heading per field, then aligned "word  meaning" lines; a list
 *        without meanings (hook sizes) prints as one line.
 * @param words {"field": [{"word", "meaning"}, ...], ...}, as built by
 *              librefish_words_to_json().
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
void output_words(const cJSON *words);

/**
 * @brief Prints database columns with their SQL types, aligned
 *        (--help-more fields).
 * @param fields A JSON array of {"column": "TYPE"} objects.
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
void output_fields(const cJSON *fields);

/**
 * @brief Prints the names of the database's tables, one per line
 *        (--help-more tables).
 * @param tables A JSON array of {"table": count} objects; only the names
 *               are printed.
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
void output_tables(const cJSON *tables);

/**
 * @brief Prints 'librefish meta' as aligned "Label  value" lines.
 * @param metadata A flat JSON object; NULL prints nothing.
 * @par Callers
 *      meta.c: librefish_command_meta()
 */
void output_metadata(const cJSON *metadata);

/**
 * @brief Sets how measurements are shown for the rest of the run.
 * @param units OUTPUT_UNITS_METRIC, _IMPERIAL or _BOTH; any other value is
 *              ignored.
 * @par Callers
 *      main.c: main()
 */
void output_set_units(output_unit_t units);

/**
 * @brief Turns JSON output mode on or off for the whole run (--json).
 *
 * In JSON mode stdout carries exactly one JSON document: commands skip
 * usage text, prompts and styled messages, and an error is printed as JSON
 * by librefish_error_finish().
 *
 * @param on true for JSON output, false for styled text.
 * @par Callers
 *      main.c: main()
 */
void output_set_json_mode(bool on);

/**
 * @brief Tells whether JSON output mode is on.
 * @return true when --json was given.
 * @par Callers
 *      30 functions in 18 files: check.c, common.c, delete.c, dispatch.c,
 *      error.c, export.c, help.c, help_more.c, images.c, import.c, init.c,
 *      input.c, list.c, main.c, meta.c, search.c, template.c, view.c
 */
bool output_json_mode(void);

/**
 * @brief Turns --include-null on or off for the whole run: empty fields are
 *        shown (as null) instead of left out.
 * @param on true to show empty fields.
 * @par Callers
 *      main.c: main()
 */
void output_set_include_null(bool on);

/**
 * @brief Tells whether --include-null is on.
 * @return true when empty fields should be shown.
 * @par Callers
 *      list.c: librefish_command_list(),
 *      list.c: librefish_command_list_all(),
 *      search.c: librefish_command_search(),
 *      view.c: librefish_command_view()
 */
bool output_include_null(void);

#endif
