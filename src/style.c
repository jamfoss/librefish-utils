/**
 * @file style.c
 * @brief The theme (STYLE) and the styled print and prompt helpers. See
 *        style.h.
 */

#include <string.h>
#include "style.h"

/** @brief The ASCII logo style_print_logo() prints. */
static const char LOGO[] = "><(((o >\n";

const style_t STYLE = {
    .heading = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_TAN_256,
                .fg_color = LIBREFISH_PALETTE_DEFAULT_TAN,
                .style = SANITTY_STYLE_BOLD},
    .label = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_TEAL_256,
              .fg_color = LIBREFISH_PALETTE_DEFAULT_TEAL,
              .color_scope = SANITTY_SCOPE_LABEL,
              .style = SANITTY_STYLE_BOLD},
    .value = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_GREEN_256,
              .fg_color = LIBREFISH_PALETTE_DEFAULT_GREEN},
    .alt_value = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_BROWN_256,
                  .fg_color = LIBREFISH_PALETTE_DEFAULT_BROWN},
    .hint = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_PINK_256,
             .fg_color = LIBREFISH_PALETTE_DEFAULT_PINK,
             .label = "hint",
             .style = SANITTY_STYLE_BOLD,
             .color_scope = SANITTY_SCOPE_LABEL},
    .success = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN_256,
                .fg_color = LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN,
                .label = "success",
                .style = SANITTY_STYLE_BOLD,
                .color_scope = SANITTY_SCOPE_LABEL},
    .warning = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_ORANGE_256,
                .fg_color = LIBREFISH_PALETTE_DEFAULT_ORANGE,
                .label = "warning",
                .style = SANITTY_STYLE_BOLD,
                .color_scope = SANITTY_SCOPE_LABEL},
    .error = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_RED_256,
              .fg_color = LIBREFISH_PALETTE_DEFAULT_RED,
              .label = "error",
              .style = SANITTY_STYLE_BOLD,
              .color_scope = SANITTY_SCOPE_LABEL},
    .dim = {.fg_color_256 = LIBREFISH_PALETTE_DEFAULT_GRAY_256,
            .fg_color = LIBREFISH_PALETTE_DEFAULT_GRAY},
    .fish = {"🐟", "><(((o>"},
    .ok = {"✔🐟", "><(((o>"},
    .fail = {"✘🐟", "><(((o>"},
};

const char *style_glyph(style_glyph_t glyph, FILE *stream)
{
    bool fancy = sanitty_is_tty(stream) && sanitty_utf8_enabled();
    return fancy ? glyph.unicode : glyph.ascii;
}

/* Previously, style_error handled error formatting, but responsibility
 * has merged into the error.c logic using the 'error' style definition
 * in style_t. librefish_error() now handles all errors and JSON error
 * output, while style_hint and style_warning are only used to display
 * to the user and disregard exit codes. */
int style_hint(const char *fmt, ...)
{
    sanitty_opts_t opts = STYLE.hint;
    opts.stream = stderr;

    va_list args;
    va_start(args, fmt);
    int written = vprintty(fmt, opts, args);
    va_end(args);
    return written;
}

int style_warning(const char *fmt, ...)
{
    sanitty_opts_t opts = STYLE.warning;
    opts.stream = stderr;

    va_list args;
    va_start(args, fmt);
    int written = vprintty(fmt, opts, args);
    va_end(args);
    return written;
}

bool style_prompt(const char *prompt_str, bool force)
{
    if (!force) {
        if (prompt_str == NULL) {
            style_warning("This is a potentially destructive operation, are "
                          "you sure you want to continue?");
        } else {
            style_warning("%s", prompt_str);
        }

        printty(" [y/N]: ", (sanitty_opts_t){.stream = stderr,
                                             .style = SANITTY_STYLE_BOLD});

        char response[8];
        if (fgets(response, sizeof(response), stdin) == NULL) {
            fprintf(stderr, "\n");
            style_warning("%s operation aborted.\n",
                          style_glyph(STYLE.fail, stderr));
            return false;
        }

        response[strcspn(response, "\n")] = '\0';

        if ((strcmp(response, "y") != 0 && strcmp(response, "Y") != 0 &&
             strcmp(response, "yes") != 0 && strcmp(response, "Yes") != 0 &&
             strcmp(response, "YES") != 0)) {
            fprintf(stderr, "\n");
            style_warning("%s operation aborted.\n",
                          style_glyph(STYLE.fail, stderr));
            return false;
        }
    }

    return true;
}

void style_print_logo(FILE *stream)
{
    if (sanitty_color_mode(stream) == SANITTY_COLOR_FULL) {
        fputs(LOGO, stream);
    }
}
