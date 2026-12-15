/**
 * @file style.h
 * @brief The look of the program in one place: the color palette, the
 *        styles named by purpose (heading, label, error ...), the glyphs,
 *        and the helpers that print warnings, hints and yes/no prompts.
 *
 * Every style is a sanitty_opts_t (lib/sanitty.h). Each color is given
 * twice: as a 256-color index (the _256 macros, with the palette's hex
 * value) and as a basic 16-color SGR code, used where the terminal has
 * only 16 colors. Color is off on terminals without color support unless
 * the user forces it with --color.
 */
#ifndef LIBREFISH_STYLE_H
#define LIBREFISH_STYLE_H

#include <stdio.h>
#include "../vendor/sanitty.h"

/* Define the default color palette. In the future, there will be selectable
 * themes in JSON format that will be loaded and used to change the color
 * and stylization. This has no effect on terminals that are dumb/colorless
 * unless the user specifies the --color flag to force enabling color. */

/* Headings, primary */
/** @brief The teal color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_TEAL_256 30 /* Inlet Teal: 1D6E78 */
/** @brief The teal color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_TEAL     36

/* Values, accents, secondary */
/** @brief The green color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_GREEN_256 107 /* Fern: 6B8E3D */
/** @brief The green color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_GREEN     32

/* Success (alternate, distinct green) */
/** @brief The lightgreen color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN_256 78 /* Seaglass: 3FC27A */
/** @brief The lightgreen color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN     92

/* Alternate for text or values */
/** @brief The brown color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_BROWN_256 173 /* Sunfire: E08E3C */
/** @brief The brown color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_BROWN     33

/* neutral_light, text or values */
/** @brief The tan color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_TAN_256 180 /* Dune Sand: D6C29A */
/** @brief The tan color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_TAN     93

/* Errors */
/** @brief The red color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_RED_256 203 /* Reef Red: E8604F */
/** @brief The red color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_RED     91

/* Warnings, accents */
/** @brief The orange color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_ORANGE_256 214 /* Sun Glint: F2B640 */
/** @brief The orange color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_ORANGE     93

/* Hints */
/** @brief The pink color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_PINK_256 175 /* Anemone: D987A8 */
/** @brief The pink color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_PINK     95

/* Neutral darks: text, values, or backgrounds */
/** @brief The black color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_BLACK_256 234 /* Ink: 12232A */
/** @brief The black color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_BLACK     90

/** @brief The gray color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_GRAY_256 238 /* Jetty: 40494A */
/** @brief The gray color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_GRAY     90

/* Neutral light: text or values */
/** @brief The white color as a 256-color index. */
#define LIBREFISH_PALETTE_DEFAULT_WHITE_256 255 /* Sea Mist: F4F3EE */
/** @brief The white color as a basic 16-color SGR code. */
#define LIBREFISH_PALETTE_DEFAULT_WHITE     37

/** @brief A symbol with a plain-text stand-in for pipes and ASCII terminals. */
typedef struct {
    const char *unicode; /**< shown on a UTF-8 terminal, e.g. "🐟" */
    const char *ascii; /**< shown everywhere else, e.g. "><(((o>" */
} style_glyph_t;

/**
 * @brief Every look the program uses, named by purpose rather than color,
 *        so a theme can change the colors without touching the code.
 */
typedef struct {
    sanitty_opts_t heading; /**< section and entry titles */
    sanitty_opts_t label; /**< field names, e.g. "Diet" */
    sanitty_opts_t value; /**< field values */
    sanitty_opts_t alt_value; /**< secondary values, e.g. paths */
    sanitty_opts_t success; /**< "success:" lines */
    sanitty_opts_t hint; /**< "hint:" lines (stderr) */
    sanitty_opts_t warning; /**< "warning:" lines and prompts (stderr) */
    sanitty_opts_t error; /**< "error:" lines (stderr) */
    sanitty_opts_t dim; /**< less important text: ids, "none" */

    style_glyph_t fish; /**< the program's fish symbol */
    style_glyph_t ok; /**< after "success:" */
    style_glyph_t fail; /**< after "error:" and on an aborted prompt */
} style_t;

/** @brief The one theme, defined in style.c (themes are planned for later) */
extern const style_t STYLE;

/**
 * @brief Picks a glyph's form for a stream.
 * @param glyph  The glyph, e.g. STYLE.ok.
 * @param stream Where it will be printed (stdout or stderr).
 * @return The Unicode form when @p stream is a terminal with a UTF-8
 *         locale, otherwise the ASCII form (pipes, files, plain terminals).
 * @par Callers
 *      10 functions in 7 files: common.c, error.c, import.c, init.c, meta.c,
 *      style.c, template.c
 */
const char *style_glyph(style_glyph_t glyph, FILE *stream);

/**
 * @brief Prints a warning to stderr in the theme's style, after its
 *        "warning:" label.
 *
 * Only prints: it records no error and does not change the exit code
 * (that is librefish_error(), error.h). Output goes through printty(), so
 * terminal control characters in the text are removed.
 *
 * @param fmt A printf format, then its arguments.
 * @return The number of bytes written, or -1 on error.
 * @par Callers
 *      delete.c: librefish_command_delete(), export.c: warn_no_images(),
 *      images.c: load_image(), import.c: confirm_overwrites(),
 *      input.c: librefish_input_write_similar(), style.c: style_prompt()
 */
int style_warning(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);

/**
 * @brief Prints a hint to stderr in the theme's style, after its "hint:"
 *        label. Like style_warning(), it only prints.
 * @param fmt A printf format, then its arguments.
 * @return The number of bytes written, or -1 on error.
 * @par Callers
 *      error.c: librefish_error_hint()
 */
int style_hint(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);

/**
 * @brief Asks a yes/no question on stderr ("... [y/N]: ") and reads the
 *        answer from stdin.
 *
 * Only an answer that starts with 'y' or 'Y' is a yes; anything else,
 * including an empty line or end of input, is a no and prints
 * "operation aborted.".
 *
 * @param prompt_str The question, printed as is (not a format); NULL uses
 *                   a general "potentially destructive operation" question.
 * @param force      true skips the question and answers yes (--force).
 * @return true for yes (or @p force), false for no.
 * @par Callers
 *      common.c: librefish_common_confirm()
 */
bool style_prompt(const char *prompt_str, bool force);

/**
 * @brief Prints the ASCII logo, on a 256-color terminal only.
 * @param stream Where to print it.
 * @par Callers
 *      (none: not called anywhere)
 */
void style_print_logo(FILE *stream);

#endif
