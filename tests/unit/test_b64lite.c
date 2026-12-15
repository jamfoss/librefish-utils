/* test_b64lite.c - checks vendor/b64lite.c: known encodings (RFC 4648 test
 * vectors), round trips of every length and every byte value, and that
 * malformed input is refused.
 * Build and run: tests/unit/run_unit.sh.
 *
 * The expected strings are the RFC 4648 section 10 vectors, written out
 * by hand, never produced by the library under test. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../vendor/b64lite.h"

static int failures = 0;
#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("FAIL  " __VA_ARGS__);                                      \
            printf("\n");                                                      \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static const char *const VECTORS[][2] = {
    {"", ""},           {"f", "Zg=="},         {"fo", "Zm8="},
    {"foo", "Zm9v"},    {"foob", "Zm9vYg=="},  {"fooba", "Zm9vYmE="},
    {"foobar", "Zm9vYmFy"},
};

/* Text that is not valid base64 must be refused (NULL) */
static const char *const MALFORMED[] = {
    "A",         /* not a multiple of 4 */
    "AAAAA",     /* not a multiple of 4 */
    "Zg=",       /* not a multiple of 4 */
    "====",      /* padding only */
    "A===",      /* 3 padding characters */
    "Zg==Zg==",  /* padding before the end */
    "AA=A",      /* '=' followed by data */
    "A=AA",      /* '=' followed by data */
    "Zm9v\n",    /* a newline */
    "Zm 9",      /* a space */
    "Zm9-",      /* base64url alphabet, not base64 */
    "Zm9_",      /* base64url alphabet, not base64 */
    "Zm9v\x80\x80\x80\x80", /* bytes over 127 */
};

int main(void)
{
    for (size_t i = 0; i < sizeof(VECTORS) / sizeof(VECTORS[0]); i++) {
        const char *plain = VECTORS[i][0];
        const char *coded = VECTORS[i][1];

        size_t n = 0;
        char *enc = b64lite_encode((const unsigned char *)plain, strlen(plain), &n);
        CHECK(enc != NULL && strcmp(enc, coded) == 0 && n == strlen(coded),
              "encode(\"%s\") = \"%s\", expected \"%s\"", plain,
              enc != NULL ? enc : "(null)", coded);
        free(enc);

        unsigned char *dec = b64lite_decode(coded, strlen(coded), &n);
        CHECK(dec != NULL && n == strlen(plain) && memcmp(dec, plain, n) == 0,
              "decode(\"%s\") is not \"%s\"", coded, plain);
        free(dec);
    }

    for (size_t i = 0; i < sizeof(MALFORMED) / sizeof(MALFORMED[0]); i++) {
        size_t n = 0;
        unsigned char *dec = b64lite_decode(MALFORMED[i], strlen(MALFORMED[i]), &n);
        CHECK(dec == NULL, "decode(\"%s\") was accepted (%zu bytes), expected refused",
              MALFORMED[i], n);
        free(dec);
    }

    /* Every length from 0 to 300, every byte value, comes back unchanged */
    unsigned char data[300];
    for (size_t i = 0; i < sizeof(data); i++) data[i] = (unsigned char)(i * 7 + 3);
    for (size_t len = 0; len <= sizeof(data); len++) {
        size_t enc_len = 0;
        size_t dec_len = 0;
        char *enc = b64lite_encode(data, len, &enc_len);
        CHECK(enc != NULL && enc_len == (len + 2) / 3 * 4 && strlen(enc) == enc_len,
              "encode of %zu bytes has length %zu", len, enc_len);
        unsigned char *dec = enc != NULL ? b64lite_decode(enc, enc_len, &dec_len) : NULL;
        CHECK(dec != NULL && dec_len == len && memcmp(dec, data, len) == 0,
              "round trip of %zu bytes changed the data", len);
        free(dec);
        free(enc);
    }

    CHECK(b64lite_encode(NULL, 3, NULL) == NULL, "encode(NULL) was accepted");
    CHECK(b64lite_decode(NULL, 4, NULL) == NULL, "decode(NULL) was accepted");

    if (failures == 0) {
        printf("ALL PASSED (0 failures)\n");
        return 0;
    }

    printf("%d FAILURE(S)\n", failures);
    return 1;
}
