/**
 * @file b64lite.c
 * @brief b64lite: base64 encoding and decoding (see b64lite.h).
 */

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include "b64lite.h"

/** @brief The 64 characters of the standard alphabet (RFC 4648), in value
 *         order: 'A' is 0, '/' is 63. */
static const char b64_alphabet[64] = {
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M',
    'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V', 'W', 'X', 'Y', 'Z',
    'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm',
    'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x', 'y', 'z',
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'};

/**
 * @brief The 6-bit value of one base64 character.
 * @param c A character of the text.
 * @return 0-63 for a character of the alphabet; -1 for anything else,
 *         including '=' (padding is handled by the caller).
 * @par Callers
 *      b64lite.c: b64lite_decode()
 */
static int base64_char_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A'; /* 0-25 */
    if (c >= 'a' && c <= 'z') return (c - 'a') + 26; /* 26-51 */
    if (c >= '0' && c <= '9') return (c - '0') + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1; /* not a valid base64 character (inluding '=') */
}

/* Output character count for algorithm should be 4 * ceil(input_len / 3.0) */
char *b64lite_encode(const unsigned char *data, size_t input_len,
                    size_t *output_len)
{
    if (data == NULL) return NULL;
    size_t num_groups = (input_len + 2) / 3;
    size_t encoded_len = num_groups * 4;
    char *out = malloc(encoded_len + 1); /* +1 for null terminator */
    if (out == NULL) return NULL;

    size_t in_pos = 0; /* index into data[], and advance by 3 each loop */
    size_t out_pos = 0; /* index into out[], and advance by 4 each loop */

    while (in_pos + 3 <= input_len) {
        /* Read in 3 raw bytes, each one gets explicitly cast to unsigned
         * char so a negative signed char value never corrupts the shift
         * math (plain 'char' is stored as being signed on most platforms */
        unsigned char b0 = data[in_pos];
        unsigned char b1 = data[in_pos + 1];
        unsigned char b2 = data[in_pos + 2];

        /* The three bytes, 8 bits each, laid end to end as 24 bits:
         *   b0: 11111111, b1: 22222222, b2: 33333333
         * We need to re-slice those same 24 bits into four 6-bit chunks */

        /* Chunk 1 = the top 6 bits of b0. Shifting right by 2 throws away
         * b0's bottom 2 bits, leaving just its top 6 in the low bits as
         * the result */
        out[out_pos++] = b64_alphabet[(b0 >> 2) & 0x3F];

        /* Chunk 2 = b0's remaining bottom 2 bits, followed by b1's top
         * 4 bits. (b0 & 0x03) isolates b0's last 2 bits; shifting them
         * left by 4 moves them into the top of a 6-bit slot. (b1 >> 4)
         * brings b1's top 4 bits down into the bottom of that same slot.
         * OR-ing combines the two halves. */
        out[out_pos++] = b64_alphabet[((b0 & 0x03) << 4) | (b1 >> 4)];

        /* Chunk 3 = b1's remaining bottom 4 bits, followed by b2's top
         * 2 bits. Same pattern as above, shifted differently. */
        out[out_pos++] = b64_alphabet[((b1 & 0x0F) << 2) | (b2 >> 6)];

        /* Chunk 4 = b2's remaining bottom 6 bits, used as-is */
        out[out_pos++] = b64_alphabet[b2 & 0x3F];

        in_pos += 3;
    }

    /* Leftover tail is either 0, 1, or 2 bytes remain (never 3, or the
     * loop above would have consumed them already). */
    size_t remaining = input_len - in_pos;

    if (remaining == 1) {
        unsigned char b0 = data[in_pos];
        out[out_pos++] = b64_alphabet[(b0 >> 2) & 0x3F];
        out[out_pos++] = b64_alphabet[((b0 & 0x03) << 4)];
        /* Only b0 exists, treat the missing b1 as all zero bits */
        out[out_pos++] = '='; /* padding, no real bits to encode */
        out[out_pos++] = '=';
    } else if (remaining == 2) {
        unsigned char b0 = data[in_pos];
        unsigned char b1 = data[in_pos + 1];

        out[out_pos++] = b64_alphabet[(b0 >> 2) & 0x3F];
        out[out_pos++] = b64_alphabet[((b0 & 0x03) << 4) | (b1 >> 4)];
        /* Only b0/b1 exist, treat the missing b2 as all zero bits */
        out[out_pos++] = b64_alphabet[(b1 & 0x0F) << 2];
        out[out_pos++] = '='; /* padding, no real bits to encode */
    }

    out[out_pos] = '\0';

    if (output_len != NULL) {
        *output_len = out_pos;
    }

    return out;
}

unsigned char *b64lite_decode(const char *data, size_t input_len,
                             size_t *output_len)
{
    if (data == NULL) return NULL;
    if (input_len % 4 != 0) return NULL; /* valid b64 is always multiple of 4 */

    int padding = 0;
    if (input_len >= 1 && data[input_len - 1] == '=') {
        padding++;
        if (input_len >= 2 && data[input_len - 2] == '=') padding++;
    }

    size_t num_groups = input_len / 4;
    size_t max_output = num_groups * 3;

    unsigned char *out = malloc(max_output > 0 ? max_output : 1);
    if (out == NULL) return NULL;

    size_t in_pos = 0;
    size_t out_pos = 0;

    for (size_t g = 0; g < num_groups; g++) {
        int is_last_group = (g == num_groups - 1);
        int group_padding = is_last_group ? padding : 0;

        char c0 = data[in_pos];
        char c1 = data[in_pos + 1];
        char c2 = data[in_pos + 2];
        char c3 = data[in_pos + 3];

        int v0 = base64_char_value(c0);
        int v1 = base64_char_value(c1);
        int v2 = (group_padding >= 1 && c2 == '=') ? 0 : base64_char_value(c2);
        int v3 = (group_padding >= 1 && c3 == '=') ? 0 : base64_char_value(c3);

        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) {
            free(out);
            return NULL; /* invalid character in the input */
        }

        unsigned char b0 = (unsigned char)((v0 << 2) | (v1 >> 4));
        unsigned char b1 = (unsigned char)(((v1 & 0x0F) << 4) | (v2 >> 2));
        unsigned char b2 = (unsigned char)(((v2 & 0x03) << 6) | v3);

        out[out_pos++] = b0;
        if (group_padding < 2) out[out_pos++] = b1;
        if (group_padding < 1) out[out_pos++] = b2;

        in_pos += 4;
    }

    if (output_len != NULL) {
        *output_len = out_pos;
    }

    return out;
}
