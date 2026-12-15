/**
 * @file sanitty.h
 * @brief Terminal capability detection and safe, colored printing for C.
 *
 * sanitty answers three questions about where your output is going - is
 * this stream a terminal, how many colors may it use, and can it display
 * UTF-8 - and provides printty(), a printf-style function that applies
 * labels, colors and styles only when the destination supports them.
 *
 * Detection follows the common conventions, in this order:
 *   1. sanitty_force_color() (e.g. a program's --color/--no-color flags)
 *   2. NO_COLOR    - any non-empty value disables color (no-color.org)
 *   3. FORCE_COLOR - 1/true/other = basic, 2 or 3 = 256 colors, even when
 *                    output is not a terminal; 0/false = no effect
 *   4. TERM / COLORTERM (POSIX) - TERM "dumb", empty or unset = none,
 *                    "*256color" or any COLORTERM = 256 colors,
 *                    anything else = basic
 *   5. Whether the specific stream is a terminal (checked per stream)
 *
 * The environment answer (steps 1-4) and the UTF-8 answer are computed
 * once and cached; the terminal check (step 5) runs on every call, so
 * stdout and stderr are judged independently (e.g. `prog 2> err.log`).
 *
 * @par Thread safety
 * The detection caches and overrides are not thread-safe. Call any
 * sanitty_force_*() functions and one query (or printty) from the main
 * thread before starting other threads; after that the caches are only
 * read. A single printty() performs several writes, so lines printed to
 * the same stream from different threads at once may interleave.
 *
 * @par Windows
 * TERM and COLORTERM are not consulted; a console defaults to 256 colors.
 * Virtual terminal (ANSI escape) processing is enabled on each stream's
 * own console handle whenever its color mode is checked. If it cannot be
 * enabled (e.g. an old console), that stream gets no color.
 */

#ifndef SANITTY_H
#define SANITTY_H

/*
 * ================================================================= Version
 */

/**
 * @name Version
 * Semantic Versioning (MAJOR.MINOR.PATCH): MAJOR = breaking changes,
 * MINOR = new features, PATCH = bug fixes. To release, change only the
 * three numbers below; the combined forms are computed from them.
 * @{
 */
#define SANITTY_VERSION_MAJOR 0 /**< breaking changes */
#define SANITTY_VERSION_MINOR 9 /**< new features */
#define SANITTY_VERSION_PATCH 0 /**< bug fixes */

/**
 * @brief The version as one comparable number: 1.2.3 -> 10203.
 *
 * Usable in preprocessor checks, e.g. `#if SANITTY_VERSION >= 10100`.
 * Assumes MINOR and PATCH stay below 100.
 */
#define SANITTY_VERSION                                            \
    (SANITTY_VERSION_MAJOR * 10000 + SANITTY_VERSION_MINOR * 100 + \
     SANITTY_VERSION_PATCH)

/**
 * @brief Turns a macro's value into a string literal (internal helper).
 *
 * Two levels are required: `#` stringifies its argument before it is
 * expanded, so the outer macro forces expansion (MAJOR -> 0) first and
 * the inner macro then stringifies the value ("0"), not the name.
 */
#define SANITTY_STRINGIFY_(x) #x
#define SANITTY_STRINGIFY(x)  SANITTY_STRINGIFY_(x) /**< the outer level */

/** @brief The version as a string literal, e.g. "0.9.0". */
#define SANITTY_VERSION_STRING                                          \
    SANITTY_STRINGIFY(SANITTY_VERSION_MAJOR)                            \
    "." SANITTY_STRINGIFY(SANITTY_VERSION_MINOR) "." SANITTY_STRINGIFY( \
        SANITTY_VERSION_PATCH)
/** @} */

#include <stdbool.h>
#include <stdio.h>
#include <stdarg.h>

/**
 * @brief Minimum size of the output buffer for sanitty_build_sgr().
 *
 * Large enough for every style plus a 256-color foreground and background
 * in one sequence.
 */
#define SANITTY_SGR_BUF_SIZE 64

/**
 * @brief Lets GCC/Clang check printty() format strings like printf().
 *
 * SANITTY_PRINTF_FMT(format param #, first variadic param #), counting
 * parameters from 1; use 0 for the second number when the arguments
 * arrive as a va_list. MinGW uses its own printf flavor; other compilers
 * (e.g. MSVC) get an empty macro so the header still compiles there.
 */
#if defined(__MINGW32__)
#  define SANITTY_PRINTF_FMT(fmt_idx, args_idx) \
      __attribute__((format(__MINGW_PRINTF_FORMAT, fmt_idx, args_idx)))
#elif defined(__GNUC__) || defined(__clang__)
#  define SANITTY_PRINTF_FMT(fmt_idx, args_idx) \
      __attribute__((format(printf, fmt_idx, args_idx)))
#else
#  define SANITTY_PRINTF_FMT(fmt_idx, args_idx)
#endif

/*
 * =================================================================== Types
 */

/**
 * @brief Which part of a printty() line receives the color and style.
 *
 * The split point is the first occurrence of the delimiter in the line
 * (see sanitty_opts_t::delimiter). This works with .label and
 * also with messages that carry their own prefix, e.g. "error: ...".
 *
 * @note If the delimiter is not found before the end of the text, or the
 *       value is not one of these three, the whole line is colored
 *       (SANITTY_SCOPE_FULL).
 * @note Because the first delimiter wins, a label that itself contains
 *       the delimiter character splits early - choose a different
 *       delimiter for such labels.
 */
typedef enum {
    SANITTY_SCOPE_FULL = 0, /**< the whole line (the default) */
    SANITTY_SCOPE_LABEL = 1, /**< up to and including the delimiter */
    SANITTY_SCOPE_TEXT = 2 /**< after the delimiter and its space */
} sanitty_scope_t;

/** @brief How much color a stream may use. */
typedef enum {
    SANITTY_COLOR_NONE, /**< no escape sequences at all */
    SANITTY_COLOR_BASIC, /**< the 16 basic colors and styles */
    SANITTY_COLOR_FULL /**< basic plus the 256-color palette */
} sanitty_color_mode_t;

/** @brief Which range a color code belongs to, for validation. */
typedef enum {
    SANITTY_COLOR_KIND_FG, /**< basic foreground is 30-37, 90-97 */
    SANITTY_COLOR_KIND_BG, /**< basic background is 40-47, 100-107 */
    SANITTY_COLOR_KIND_256 /**< 256 palette index is 0-255 */
} sanitty_color_kind_t;

/**
 * @brief A snapshot of one stream's capabilities.
 *
 * Returned by value from sanitty_query(), so each caller owns its copy.
 */
typedef struct {
    bool is_tty; /**< the stream is a terminal */
    sanitty_color_mode_t color_mode; /**< what printty() would use */
    bool utf8_enabled; /**< UTF-8 output (global setting) */
} sanitty_capabilities_t;

/**
 * @brief Options for printty() and vprintty().
 *
 * Designed so that zero-initialization gives safe defaults - stdout, a
 * ':' delimiter, full-line scope, no color or style, and escape sequences
 * stripped from the text:
 * @code
 * printty("plain\n", (sanitty_opts_t){0});
 * printty("%d fish\n", (sanitty_opts_t){ .label = "info",
 *         .fg_color = 32, .color_scope = SANITTY_SCOPE_LABEL }, 3);
 * @endcode
 *
 * Color codes of 0 mean "no color". If both a 256-color and a basic code
 * are set, the 256-color one is used when the stream supports FULL and
 * the basic one otherwise. Unsupported or out-of-range codes are skipped
 * silently, never an error.
 *
 * @note Palette index 0 (black) cannot be requested through the *_256
 *       fields, because 0 means "none". Use index 16 (also black) or the
 *       basic codes 30/40 instead.
 */
typedef struct {
    /** Pass raw escape sequences in the text through instead of stripping
     *  them. Leave false for any text that may contain outside data - see
     *  printty(). Ignored (always stripped) when color is off. */
    bool allow_escapes;
    FILE *stream; /**< destination; NULL means stdout */
    /** Optional prefix printed as "<label><delimiter> <text>". NULL or ""
     *  means no label. */
    const char *label;
    char delimiter; /**< label separator; '\0' means ':' */
    sanitty_scope_t color_scope; /**< what part gets colored */
    unsigned int style; /**< SANITTY_STYLE_* flags, combine with | */
    int fg_color; /**< basic foreground: 30-37, 90-97; 0 = none */
    int bg_color; /**< basic background: 40-47, 100-107; 0 = none */
    int fg_color_256; /**< 256-color foreground: 1-255; 0 = none */
    int bg_color_256; /**< 256-color background: 1-255; 0 = none */
} sanitty_opts_t;

/**
 * @brief Text styles for sanitty_opts_t::style.
 *
 * Bit flags: combine several with |, e.g.
 * `SANITTY_STYLE_BOLD | SANITTY_STYLE_UNDERLINE`.
 * Styles are emitted only when the stream's color mode is not
 * SANITTY_COLOR_NONE. Some terminals ignore blink, italic or strike.
 */
typedef enum {
    SANITTY_STYLE_NONE = 0,
    SANITTY_STYLE_BOLD = 1 << 0, /**< SGR 1 - 0b0000001 */
    SANITTY_STYLE_DIM = 1 << 1, /**< SGR 2 - 0b0000010 */
    SANITTY_STYLE_ITALIC = 1 << 2, /**< SGR 3 - 0b0000100 */
    SANITTY_STYLE_UNDERLINE = 1 << 3, /**< SGR 4 - 0b0001000 */
    SANITTY_STYLE_BLINK = 1 << 4, /**< SGR 5 - 0b0010000 */
    SANITTY_STYLE_REVERSE = 1 << 5, /**< SGR 7 - 0b0100000 */
    SANITTY_STYLE_STRIKE = 1 << 6 /**< SGR 9 - 0b1000000 */
} sanitty_style_t;

/*
 * ====================================================== Capability queries
 */

/**
 * @brief Everything sanitty knows about one stream, in one call.
 * @param stream The stream to ask about; NULL means stdout.
 * @return A snapshot by value (the caller's own copy, never overwritten
 *         by later calls).
 */
sanitty_capabilities_t sanitty_query(FILE *stream);

/**
 * @brief Whether a stream is connected to a terminal.
 * @param stream The stream to ask about; NULL means stdout.
 * @return true for a terminal; false for a file, pipe, or a stream with
 *         no underlying file descriptor (e.g. a memory stream).
 */
bool sanitty_is_tty(FILE *stream);

/**
 * @brief The color level printty() would use for this stream.
 * @param stream The stream to ask about; NULL means stdout.
 * @return SANITTY_COLOR_NONE, SANITTY_COLOR_BASIC or SANITTY_COLOR_FULL.
 *
 * Combines the cached environment policy (see the file description) with
 * whether this particular stream is a terminal. Forced color
 * (FORCE_COLOR or sanitty_force_color(true)) applies even when the
 * stream is not a terminal.
 */
sanitty_color_mode_t sanitty_color_mode(FILE *stream);

/**
 * @brief Whether output should use UTF-8.
 * @return true if UTF-8 is enabled.
 *
 * This is a global setting, not per stream: on POSIX it comes from the
 * locale variables (the first set of LC_ALL, LC_CTYPE, LANG containing
 * "UTF-8"/"utf8", ignoring case); on Windows from the console output
 * code page. Computed once and cached; respects sanitty_force_utf8().
 */
bool sanitty_utf8_enabled(void);

/*
 * =============================================================== Overrides
 */

/**
 * @brief Override color detection, e.g. for --color / --no-color flags.
 * @param enabled true: use color even when output is not a terminal, at
 *                the detected level (or basic if none was detected).
 *                false: never use color.
 *
 * Takes precedence over NO_COLOR and FORCE_COLOR. May be called at any
 * time; it takes effect on the next query or printty(). There is no way
 * to return to automatic detection once an override is set.
 */
void sanitty_force_color(bool enabled);

/**
 * @brief Override UTF-8 detection.
 * @param enabled true: print UTF-8 as-is. false: printty() replaces
 *                non-ASCII characters (see sanitty_sanitize_to_ascii()).
 *
 * May be called at any time; it takes effect on the next call. There is
 * no way to return to automatic detection once an override is set.
 */
void sanitty_force_utf8(bool enabled);

/*
 * ========================================================== String helpers
 */

/**
 * @brief Checks that a string is valid UTF-8, without changing it.
 * @param text A NUL-terminated string.
 * @return true when every character is a complete, shortest-form UTF-8
 *         sequence (plain ASCII counts); false for NULL, a stray or
 *         missing continuation byte, an overlong form, a UTF-16 surrogate
 *         or a code point above U+10FFFF.
 *
 * The same rules sanitty_strip_controls() uses to drop bad bytes, as a
 * yes/no answer: use it to refuse input instead of silently cleaning it.
 * Control characters are valid UTF-8, so check those separately if they
 * matter.
 */
bool sanitty_utf8_valid(const char *text);

/**
 * @brief Checks that a string is plain 7-bit ASCII, without changing it.
 * @param text A NUL-terminated string.
 * @return true when every byte is below 0x80 (control characters
 *         included); false for NULL or any other byte.
 */
bool sanitty_ascii_valid(const char *text);

/**
 * @brief Remove terminal escape sequences from a string, in place.
 * @param buf A NUL-terminated, writable string; NULL does nothing.
 *
 * Removes CSI sequences (colors, cursor movement, screen clearing), OSC
 * sequences (window titles, hyperlinks; ended by BEL or ESC backslash),
 * and other types of ESC sequences. The string can only shrink, so no
 * extra space is needed. For untrusted text, combine with
 * sanitty_strip_controls() for sanitizing strings completely.
 */
void sanitty_strip_escapes(char *buf);

/**
 * @brief Remove terminal control characters from a string, in place.
 * @param buf A NUL-terminated, writable string; NULL does nothing.
 *
 * Removes C0 controls and DEL except for tab, newlines, and carriage
 * return directly before a newline (Windows/DOS). Also, removes C1
 * controls in both raw 8-bit form or written in UTF-8, as well as
 * bytes that do not form a valid UTF-8 character.
 * Run sanitty_strip_escapes() first, or escape sequences lose their
 * ESC control character and leave behind the remaining sequence as
 * plain text in the string.
 */
void sanitty_strip_controls(char *buf);

/**
 * @brief Replace non-ASCII characters with spaces, in place.
 * @param buf A NUL-terminated, writable string; NULL does nothing.
 *
 * Each run of consecutive non-ASCII bytes becomes a single space, so a
 * multi-byte UTF-8 character becomes one space, and so do several
 * adjacent ones ("a" + two emoji + "b" -> "a b").
 */
void sanitty_sanitize_to_ascii(char *buf);

/**
 * @brief Whether a color code is valid and usable in a given mode.
 * @param code The SGR color code or 256-color palette index.
 * @param kind Which range to check against (see sanitty_color_kind_t).
 * @param mode The color mode to check for, e.g. from
 *             sanitty_color_mode().
 * @return true if usable. A code of 0 ("no color") is always true;
 *         anything else is false in SANITTY_COLOR_NONE, and 256-color
 *         indexes are true only in SANITTY_COLOR_FULL.
 */
bool sanitty_color_code_supported(int code, sanitty_color_kind_t kind,
                                  sanitty_color_mode_t mode);

/**
 * @brief Build the SGR escape sequence for a set of options.
 * @param out Buffer to write the sequence into.
 * @param out_size Size of out; must be at least SANITTY_SGR_BUF_SIZE.
 * @param opts The style and color fields to use; NULL produces nothing.
 * @param mode The color mode to build for, e.g. from
 *             sanitty_color_mode().
 * @return The length of the sequence written, or 0 if there is nothing
 *         to emit (mode is NONE, no usable codes, or invalid arguments).
 *         When out is usable, it always holds a valid string afterward
 *         (empty when 0 is returned).
 *
 * Unsupported codes are skipped. Use this to color output that does not
 * go through printty(); end the colored text with "\033[0m".
 */
size_t sanitty_build_sgr(char *out, size_t out_size, const sanitty_opts_t *opts,
                         sanitty_color_mode_t mode);

/*
 * ================================================================ Printing
 */

/**
 * @brief Display a helpful reference of available ANSI escape sequences.
 * @param stream The file stream to target for determining color. NULL
 *               means stdout.
 *
 * A small helper that can print various escape sequence reference charts
 * depending on the terminal's detected capabilities.
 */
void printty_color_chart(FILE *stream);

/**
 * @brief printty() taking a va_list, for writing your own wrappers.
 * @param fmt A printf-style format string.
 * @param opts Printing options (see sanitty_opts_t).
 * @param args The format arguments, already started with va_start().
 * @return The same as printty().
 *
 * Does not call va_end(); the caller that called va_start() must. args
 * is used up afterward - va_copy() it first to use it again.
 */
int vprintty(const char *fmt, sanitty_opts_t opts, va_list args)
    SANITTY_PRINTF_FMT(1, 0);

/**
 * @brief printf() with an optional label, colors and styles, applied
 *        only when the destination stream supports them.
 * @param fmt A printf-style format string (checked at compile time by
 *            GCC/Clang, like printf).
 * @param opts Printing options (see sanitty_opts_t); `{0}` gives
 *             plain, safe output to stdout.
 * @param ... The format arguments.
 * @return The number of bytes written, including any escape sequence
 *         bytes, or -1 if fmt is NULL, formatting fails, memory runs out,
 *         or a write fails.
 *
 * @warning Escape injection: by default (allow_escapes = false) escape
 *          sequences and control characters in the formatted text are
 *          stripped, so untrusted data such as file contents, network
 *          input or user names cannot move the cursor, rewrite the screen
 *          or retitle the window. Set allow_escapes = true only for text
 *          you fully control. When color is off for the stream, escapes
 *          are always stripped regardless.
 *
 * @note Like printf(), a write error on a buffered stream may only be
 *       reported later, by fflush() or fclose().
 * @note When UTF-8 is disabled, non-ASCII text is replaced as described
 *       in sanitty_sanitize_to_ascii().
 * @note The color reset is placed before a single trailing newline. In a
 *       multi-line message the color (notably a background) spans every
 *       line; with "\r\n" endings the reset lands after the "\r", which
 *       is harmless.
 * @note Output stops at an embedded NUL byte (e.g. from "%c" with 0).
 * @note Stripping removes a lone "\r", so a line that rewrites itself,
 *       such as a progress bar, needs 'allow_escapes = true' on a
 *       terminal. When color is off for the stream, "\r" is always
 *       removed.
 */
int printty(const char *fmt, sanitty_opts_t opts, ...) SANITTY_PRINTF_FMT(1, 3);

/**
 * @brief Print a commonly labeled message at a fixed level, always in safe
 * mode.
 * @param fmt A printf-style format string.
 * @param ... The format arguments.
 * @return The number of bytes written, including any escape sequence
 *         bytes, or -1 if fmt is NULL, formatting fails, memory runs out,
 *         or a write fails. The debug wrapper returns 0 while debug is
 *         turned off.
 *
 * Info goes to stdout; waiting, hint, warning, error and debug go to
 * stderr. Only the label is colored. For other streams, colors or labels,
 * call printty().
 * @{
 */
int printty_info(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @copydoc printty_info
 * This one: label "wait", bold and blinking, to stderr. */
int printty_waiting(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @copydoc printty_info
 * This one: label "hint", to stderr. */
int printty_hint(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @copydoc printty_info
 * This one: label "warning", to stderr. */
int printty_warning(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @copydoc printty_info
 * This one: label "error", to stderr. */
int printty_error(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @copydoc printty_info
 * This one: label "[debug]", to stderr, only after
 * sanitty_set_debug(true). */
int printty_debug(const char *fmt, ...) SANITTY_PRINTF_FMT(1, 2);
/** @} */

/**
 * @brief Turn printty_debug() output on or off. It starts off.
 * @param enabled true to print debug messages, false to discard them.
 *
 * Like other settings, call it before starting threads.
 */
void sanitty_set_debug(bool enabled);
#endif
