/**
 * @file b64lite.h
 * @brief b64lite: a small base64 encoder and decoder (RFC 4648, the
 *        standard alphabet with '+' and '/', padded with '=').
 *
 * Two functions, no state, no dependencies beyond the C standard library.
 * Both return memory from malloc() that the caller frees with free().
 */

#ifndef B64LITE_H
#define B64LITE_H

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>

/**
 * @brief Encodes bytes as base64 text.
 * @param data       The bytes; may hold any values, including '\0'.
 * @param input_len  How many bytes to encode; 0 gives an empty string.
 * @param output_len Receives the length of the text (without its '\0');
 *                   may be NULL.
 * @return A new NUL-terminated string of 4 * ceil(input_len / 3)
 *         characters, padded with '='; NULL when @p data is NULL or memory
 *         runs out. Free it with free().
 */
char *b64lite_encode(const unsigned char *data, size_t input_len,
                    size_t *output_len);
/**
 * @brief Decodes base64 text back into bytes.
 *
 * Strict: the text must be a whole number of 4-character groups, use only
 * the standard alphabet, and have '=' padding only at the very end. Remove
 * whitespace and line breaks first; they are refused.
 *
 * @param data       The base64 text (need not be NUL-terminated).
 * @param input_len  Its length in characters; a multiple of 4 (0 gives an
 *                   empty result).
 * @param output_len Receives the number of bytes decoded; may be NULL.
 * @return A new buffer of the decoded bytes (not NUL-terminated: use
 *         @p output_len), or NULL when @p data is NULL, the text is not
 *         valid base64, or memory runs out. Free it with free().
 */
unsigned char *b64lite_decode(const char *data, size_t input_len,
                             size_t *output_len);
#endif
