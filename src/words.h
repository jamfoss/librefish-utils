/**
 * @file words.h
 * @brief The allowed words of every field that only takes a fixed list of
 *        words (water_type, diet, reel_type ...), each with a short meaning
 *        for people who do not know the term.
 *
 * One table is used three ways: to check a value before it reaches the
 * database (a clear error instead of a failed CHECK rule), for the error
 * hint that lists the allowed words, and for 'librefish --help-more fields',
 * which prints every word with its meaning. The schema's CHECK rules in
 * db.c hold the same lists; tests/smoke/check_words.py makes sure the two
 * agree.
 */

#ifndef LIBREFISH_WORDS_H
#define LIBREFISH_WORDS_H

#include <stdbool.h>
#include "../vendor/cJSON.h"

/** @brief One allowed word of one field */
typedef struct {
    const char *field; /**< the field, e.g. "diet" */
    const char *word; /**< the stored word, e.g. "piscivore" */
    const char *meaning; /**< what it means, e.g. "eats mostly other fish" */
} librefish_word_t;

/**
 * @brief Tells whether a field only takes the words of a list.
 * @param field A field name of any table.
 * @return true when the field has a word list.
 * @par Callers
 *      common.c: librefish_common_list_columns(), list.c: parse_where(),
 *      words.c: librefish_words_to_json()
 */
bool librefish_words_field_has_list(const char *field);

/**
 * @brief Checks a text value against the rules of its field: the word list
 *        of a word-list field, lowercase for the lowercase text fields.
 *        Reports an INVALID_VALUE error with a hint (the allowed words)
 *        when it breaks one.
 * @param field The field the value is for.
 * @param value The value to check.
 * @return true when the field has no word list or the value is in it.
 * @par Callers
 *      input.c: add_entity_item(), input.c: resolve_text_value(),
 *      list.c: parse_where()
 */
bool librefish_words_check(const char *field, const char *value);

/**
 * @brief Builds the word lists as JSON:
 *        {"diet": [{"word": "piscivore", "meaning": "..."}, ...], ...}.
 * @param field One field to build, or NULL for every field.
 * @return A new object the caller frees with cJSON_Delete(), or NULL when
 *         @p field has no word list or memory runs out. (Out of memory part
 *         way through returns the lists built so far.)
 * @par Callers
 *      help_more.c: librefish_command_help()
 */
cJSON *librefish_words_to_json(const char *field);

#endif
