/* test_error.c - checks src/error.c: the status table, the errno mapping
 * and how librefish_error_finish() picks the exit code.
 * Build and run: tests/unit/run_unit.sh. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../src/error.h"

static int failures = 0;
#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("FAIL  " __VA_ARGS__);                                      \
            printf("\n");                                                      \
            failures++;                                                        \
        }                                                                      \
    } while (0)

int main(void)
{
    /* every status has a real row: message, name, sane exit code */
    for (int i = 0; i < LIBREFISH_STATUS_COUNT; i++) {
        librefish_error_status_t st = (librefish_error_status_t)i;
        CHECK(strcmp(librefish_error_message(st), "unknown") != 0,
              "status %d has no message", i);
        CHECK(strcmp(librefish_error_name(st), "unknown") != 0,
              "status %d has no name", i);
        int code = librefish_error_exit_code_for(st);
        CHECK(code >= 0 && code <= 5, "status %d exit code %d", i, code);
        CHECK((code == 0) == (st == LIBREFISH_OK),
              "only LIBREFISH_OK may exit 0 (status %d)", i);
    }

    /* the published contract */
    CHECK(librefish_error_exit_code_for(LIBREFISH_ERROR_USAGE) == 2, "usage");
    CHECK(librefish_error_exit_code_for(LIBREFISH_ERROR_NOT_FOUND) == 3, "nf");
    CHECK(librefish_error_exit_code_for(LIBREFISH_ERROR_INVALID_VALUE) == 4,
          "invalid");
    CHECK(librefish_error_exit_code_for(LIBREFISH_ERROR_TOO_LARGE) == 4, "large");
    CHECK(librefish_error_exit_code_for(LIBREFISH_ERROR_DUPLICATE) == 5, "dup");

    /* out-of-range values never crash and never return NULL */
    int bad[] = {-1, LIBREFISH_STATUS_COUNT, 99, 1 << 20};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        librefish_error_status_t st = (librefish_error_status_t)bad[i];
        CHECK(strcmp(librefish_error_message(st), "unknown") == 0,
              "bad msg %d", bad[i]);
        CHECK(strcmp(librefish_error_name(st), "unknown") == 0, "bad name %d",
              bad[i]);
        CHECK(librefish_error_exit_code_for(st) == 1, "bad exit %d", bad[i]);
    }

    /* errno mapping */
    CHECK(librefish_error_from_errno(ENOENT) == LIBREFISH_ERROR_FILE_NOT_FOUND,
          "ENOENT");
    CHECK(librefish_error_from_errno(ENOTDIR) == LIBREFISH_ERROR_FILE_NOT_FOUND,
          "ENOTDIR");
    CHECK(librefish_error_from_errno(EACCES) == LIBREFISH_ERROR_PERMISSION,
          "EACCES");
    CHECK(librefish_error_from_errno(EROFS) == LIBREFISH_ERROR_PERMISSION, "EROFS");
    CHECK(librefish_error_from_errno(EFBIG) == LIBREFISH_ERROR_TOO_LARGE, "EFBIG");
    CHECK(librefish_error_from_errno(ENOMEM) == LIBREFISH_ERROR_NO_MEMORY,
          "ENOMEM");
    CHECK(librefish_error_from_errno(0) == LIBREFISH_ERROR_FILE_IO, "0");
    CHECK(librefish_error_from_errno(EIO) == LIBREFISH_ERROR_FILE_IO, "EIO");

    /* finish(): success stays 0; an unreported non-1 code (search's 3)
     * passes through; after an error, the FIRST recorded status decides. */
    CHECK(librefish_error_finish(EXIT_SUCCESS) == 0, "finish success");
    CHECK(librefish_error_finish(3) == 3, "finish passes 3 through");
    CHECK(librefish_error_finish(EXIT_FAILURE) == 1, "finish unreported 1");

    librefish_error(LIBREFISH_ERROR_NOT_FOUND, "test: first error (expected)");
    librefish_error(LIBREFISH_ERROR_DUPLICATE, "test: second error (expected)");
    CHECK(librefish_error_finish(EXIT_FAILURE) == 3, "first error wins");
    CHECK(librefish_error_finish(EXIT_SUCCESS) == 0, "success ignores error");

    printf("%s (%d failures)\n", failures ? "FAILED" : "ALL PASSED", failures);
    return failures ? 1 : 0;
}
