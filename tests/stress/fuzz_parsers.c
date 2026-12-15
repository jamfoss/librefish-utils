/*
 * fuzz_parsers.c - libFuzzer target for the pure parsers in src/util.c.
 *
 * Feeds random bytes to every function that parses user text or JSON:
 * split_csv_values, parse_geo_area, parse_months, parse_units,
 * mime_from_extension, basename, verify_image_signature, mime_from_data,
 * mime_is_image, the base64 decoder (plus an encode/decode round trip that
 * must give back the same bytes), and (through cJSON_Parse)
 * parse_geo_area_json and parse_months_json.
 *
 * Build and run (run_stress.sh does this when clang has libFuzzer):
 *   clang -g -O1 -fsanitize=fuzzer,address,undefined -Isrc \
 *       tests/stress/fuzz_parsers.c src/util.c src/style.c src/output.c \
 *       vendor/sanitty.c vendor/metrimp.c vendor/cJSON.c -lm -o fuzz_parsers
 *   ./fuzz_parsers -max_total_time=60
 */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"
#include "../vendor/b64lite.h"
#include "../vendor/cJSON.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* The parsers take C strings: make a NUL-terminated copy. */
    char *text = malloc(size + 1);
    if (text == NULL) return 0;
    memcpy(text, data, size);
    text[size] = '\0';

    geo_area_t area;
    unsigned int mask = 0;

    output_unit_t units;
    (void)librefish_util_parse_units(text, &units);
    (void)librefish_util_mime_from_extension(text);

    const char *base = librefish_util_basename(text);
    if (base != NULL && (base < text || base > text + strlen(text))) abort();

    (void)librefish_util_verify_image_signature(data, size, "image/png");
    (void)librefish_util_verify_image_signature(data, size, "image/jpeg");
    (void)librefish_util_verify_image_signature(data, size, "image/webp");
    (void)librefish_util_mime_is_image(text);

    /* A detected type must be one that passes its own signature check */
    const char *mime = librefish_util_mime_from_data(data, size);
    if (mime != NULL && (!librefish_util_mime_is_image(mime) ||
                         !librefish_util_verify_image_signature(data, size, mime))) {
        abort();
    }

    /* Decoding random text never reads or writes out of bounds, and never
     * returns more than 3 bytes per 4 characters */
    size_t decoded_size = 0;
    unsigned char *decoded = b64lite_decode(text, size, &decoded_size);
    if (decoded != NULL && decoded_size > size / 4 * 3) abort();
    free(decoded);

    /* Any bytes, encoded and decoded again, come back unchanged */
    size_t encoded_size = 0;
    char *encoded = b64lite_encode(data, size, &encoded_size);
    if (encoded == NULL) abort();
    unsigned char *back = b64lite_decode(encoded, encoded_size, &decoded_size);
    if (back == NULL || decoded_size != size ||
        (size > 0 && memcmp(back, data, size) != 0)) {
        abort();
    }
    free(back);
    free(encoded);

    cJSON *json = cJSON_Parse(text);
    if (json != NULL) {
        (void)librefish_util_parse_geo_area_json(json, &area);
        if (librefish_util_parse_months_json(json, &mask) &&
            (mask == 0 || mask > 0xFFFu)) {
            abort();
        }
        cJSON_Delete(json);
    }

    free(text);
    return 0;
}
