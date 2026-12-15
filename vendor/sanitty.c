/**
 * @file sanitty.c
 * @brief sanitty: terminal capability detection and safe, colored printing
 *        (see sanitty.h).
 *
 * The sections follow sanitty.h, in the same order and with the same
 * names: capability queries, overrides, string helpers, printing. The
 * detection results and overrides are cached in the file-scope variables
 * below, so the environment is read once per program run.
 */

/* expose POSIX functions (fileno) under strict -std=c99 */
#ifndef _POSIX_C_SOURCE
#  define _POSIX_C_SOURCE 200809L /**< POSIX.1-2008, for fileno() */
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <limits.h>

#include "sanitty.h"

/** @brief The escape sequence that ends every color and style (SGR 0). */
#define SGR_RESET "\033[0m"

#ifdef _WIN32
#  include <windows.h>
#  include <io.h>
#  define isatty _isatty
#  define fileno _fileno
#else
#  include <unistd.h>
#endif

static bool cached_utf8 = false; /**< the UTF-8 answer, once computed */
static bool utf8_computed = false; /**< cached_utf8 holds the answer */
static bool color_override_set = false; /**< sanitty_force_color() called */
static bool color_override_value = false; /**< its argument */
static bool utf8_override_set = false; /**< sanitty_force_utf8() called */
static bool utf8_override_value = false; /**< its argument */
static bool debug_enabled = false; /**< printty_debug() prints */

/** @brief What the environment allows, before looking at a stream. */
typedef struct {
    sanitty_color_mode_t tier; /**< best color level allowed if output is term */
    bool forced; /**< use the tier even if the output isn't a terminal */
} color_policy_t;

static color_policy_t cached_policy; /**< the policy, once computed */
static bool policy_computed = false; /**< cached_policy holds the answer */

/*
 * ====================================================== Capability queries
 */

/**
 * @brief Whether a stream is a terminal.
 * @param stream The stream.
 * @return false as well for a stream without a file descriptor (e.g. a
 *         memory stream).
 * @par Callers
 *      sanitty.c: color_mode_for(), sanitty_is_tty()
 */
static bool stream_is_tty(FILE *stream)
{
    int fd = fileno(stream);
    return fd >= 0 && isatty(fd) != 0;
}

/**
 * @brief Whether an environment variable is set to a non-empty value.
 * @param name The variable's name.
 * @return false when it is unset or empty.
 * @par Callers
 *      sanitty.c: detect_color_policy(), detect_utf8()
 */
static bool env_is_set(const char *name)
{
    const char *val = getenv(name);
    return val != NULL && val[0] != '\0';
}

/**
 * @brief Reads FORCE_COLOR.
 * @return SANITTY_COLOR_FULL for "2" or "3"; SANITTY_COLOR_NONE when it is
 *         unset, empty, "0" or "false" (no effect, see detect_color_policy());
 *         SANITTY_COLOR_BASIC for any other value.
 * @par Callers
 *      sanitty.c: detect_color_policy()
 */
static sanitty_color_mode_t read_force_color_env(void)
{
    const char *env_force = getenv("FORCE_COLOR");
    if (env_force == NULL || env_force[0] == '\0') return SANITTY_COLOR_NONE;

    if (strcmp(env_force, "2") == 0 || strcmp(env_force, "3") == 0) {
        return SANITTY_COLOR_FULL;
    } else if (strcmp(env_force, "0") == 0 || strcmp(env_force, "false") == 0) {
        return SANITTY_COLOR_NONE;
    }

    return SANITTY_COLOR_BASIC;
}

#ifdef _WIN32
/**
 * @brief Windows only: turns on escape-sequence (VT) processing for the
 *        console behind a stream.
 * @param stream The stream.
 * @return false when the stream is not a console, or the console cannot
 *         do it (e.g. an old Windows version).
 * @par Callers
 *      sanitty.c: color_mode_for()
 */
static bool enable_windows_vt(FILE *stream)
{
    /* ANSI/VT codes are off by default on Windows consoles - this one
     * call enables them per stream/console */
    HANDLE h = (HANDLE)_get_osfhandle(_fileno(stream));
    if (h == INVALID_HANDLE_VALUE) return false;

    DWORD mode = 0;
    if (!GetConsoleMode(h, &mode)) return false;
    if (!SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
        return false;
    return true;
}
#endif

/* reads only environment variables, answer is same for every stream */
/**
 * @brief Works out the color policy from the environment alone: NO_COLOR,
 *        then FORCE_COLOR, then TERM and COLORTERM (a console on Windows
 *        always allows 256 colors). Steps 2-4 of the order in sanitty.h.
 * @return The best tier allowed, and whether it is forced (applies even
 *         when the output is not a terminal).
 * @par Callers
 *      sanitty.c: color_policy()
 */
static color_policy_t detect_color_policy(void)
{
    color_policy_t policy = {SANITTY_COLOR_NONE, false};

    if (env_is_set("NO_COLOR")) return policy;

    /* If FORCE_COLOR is not set to anything specific or even is specifically
     * set to 0/false, we skip over it and continue with natural detection.
     * If the user wants to actually force the color "false" or '0', they
     * need to use the appropriate environment variable 'NO_COLOR', otherwise
     * we return whatever the user forced the color mode to be */
    sanitty_color_mode_t force_color_mode = read_force_color_env();
    if (force_color_mode != SANITTY_COLOR_NONE) {
        policy.tier = force_color_mode;
        policy.forced = true;
        return policy;
    }

#ifdef _WIN32
    policy.tier = SANITTY_COLOR_FULL;
#else
    const char *term = getenv("TERM");
    if (term == NULL || term[0] == '\0' || strcmp(term, "dumb") == 0)
        return policy;
    if (strstr(term, "256color") != NULL || env_is_set("COLORTERM")) {
        policy.tier = SANITTY_COLOR_FULL;
    } else {
        policy.tier = SANITTY_COLOR_BASIC;
    }
#endif
    return policy;
}

/**
 * @brief POSIX only: whether a locale name says UTF-8 ("utf8" or "utf-8",
 *        in any case, anywhere in the name, e.g. "en_US.UTF-8").
 * @param text The locale name.
 * @return true when it names UTF-8.
 * @par Callers
 *      sanitty.c: detect_utf8()
 */
#ifndef _WIN32
static bool names_utf8(const char *text)
{
    for (; *text != '\0'; text++) {
        if ((text[0] != 'u' && text[0] != 'U') ||
            (text[1] != 't' && text[1] != 'T') ||
            (text[2] != 'f' && text[2] != 'F')) {
            continue;
        }

        const char *rest = text + 3;
        if (*rest == '-') rest++;
        if (*rest == '8') return true;
    }

    return false;
}
#endif

/**
 * @brief Whether the output should be UTF-8: on Windows the console's
 *        output code page; on POSIX the first set of LC_ALL, LC_CTYPE and
 *        LANG.
 * @return true for UTF-8.
 * @par Callers
 *      sanitty.c: sanitty_utf8_enabled()
 */
static bool detect_utf8(void)
{
#ifdef _WIN32
    return GetConsoleOutputCP() == CP_UTF8;
#else
    /* POSIX locale precedence: LC_ALL overrides every other LC_*
     * variable, LC_CTYPE specifically governs character encoding,
     * LANG is the fallback default */
    const char *vars[] = {"LC_ALL", "LC_CTYPE", "LANG"};
    const char *locale = NULL;

    for (int i = 0; i < 3; i++) {
        if (env_is_set(vars[i])) {
            locale = getenv(vars[i]);
            break;
        }
    }

    if (locale != NULL && names_utf8(locale)) return true;

    return false;
#endif
}

/* cached getter, where --color and --no-color overrides apply */
/**
 * @brief The color policy, worked out once (detect_color_policy()) and
 *        cached. A sanitty_force_color() override replaces it: true gives
 *        the detected tier (at least SANITTY_COLOR_BASIC), forced; false
 *        gives no color.
 * @return The cached policy.
 * @par Callers
 *      sanitty.c: color_mode_for()
 */
static const color_policy_t *color_policy(void)
{
    if (!policy_computed) {
        if (color_override_set && color_override_value) {
            color_policy_t detected = detect_color_policy();
            cached_policy.tier = (detected.tier != SANITTY_COLOR_NONE)
                                     ? detected.tier
                                     : SANITTY_COLOR_BASIC;
            cached_policy.forced = true;
        } else if (color_override_set) {
            cached_policy.tier = SANITTY_COLOR_NONE;
            cached_policy.forced = false;
        } else {
            cached_policy = detect_color_policy(); /* copy struct */
        }

        policy_computed = true;
    }

    return &cached_policy;
}

/* environment says no -> NONE, forced -> tier, not a terminal -> NONE, tier */
/**
 * @brief The color mode for one stream: the cached policy, applied to
 *        whether this stream is a terminal (a forced policy skips that
 *        check). On Windows it also turns on the console's VT processing.
 * @param stream The stream (not NULL).
 * @return The stream's color mode.
 * @par Callers
 *      sanitty.c: sanitty_color_mode(), printty_color_chart(), vprintty()
 */
static sanitty_color_mode_t color_mode_for(FILE *stream)
{
    const color_policy_t *policy = color_policy();
    if (policy->tier == SANITTY_COLOR_NONE) return SANITTY_COLOR_NONE;

    if (policy->forced) {
#ifdef _WIN32
        (void)enable_windows_vt(stream);
#endif
        return policy->tier;
    }

    if (!stream_is_tty(stream)) return SANITTY_COLOR_NONE;
#ifdef _WIN32
    if (!enable_windows_vt(stream)) return SANITTY_COLOR_NONE;
#endif
    return policy->tier;
}

/**
 * @brief The stream to use: NULL means stdout.
 * @param stream The caller's stream, or NULL.
 * @return @p stream, or stdout when it is NULL.
 * @par Callers
 *      sanitty.c: sanitty_is_tty(), sanitty_color_mode(),
 *      printty_color_chart()
 */
static FILE *resolve_stream(FILE *stream)
{
    return (stream != NULL) ? stream : stdout;
}

sanitty_capabilities_t sanitty_query(FILE *stream)
{
    sanitty_capabilities_t caps; /* local struct is filled in per-stream */
    caps.is_tty = sanitty_is_tty(stream);
    caps.color_mode = sanitty_color_mode(stream);
    caps.utf8_enabled = sanitty_utf8_enabled();
    return caps; /* don't return a pointer, only the value */
}

bool sanitty_is_tty(FILE *stream)
{
    return stream_is_tty(resolve_stream(stream));
}

sanitty_color_mode_t sanitty_color_mode(FILE *stream)
{
    return color_mode_for(resolve_stream(stream));
}

bool sanitty_utf8_enabled(void)
{
    if (!utf8_computed) {
        cached_utf8 = utf8_override_set ? utf8_override_value : detect_utf8();
        utf8_computed = true;
    }

    return cached_utf8;
}

/*
 * =============================================================== Overrides
 */

void sanitty_force_color(bool enabled)
{
    color_override_set = true;
    color_override_value = enabled;
    policy_computed = false; /* recompute the cache on the next call */
}

void sanitty_force_utf8(bool enabled)
{
    utf8_override_set = true;
    utf8_override_value = enabled;
    utf8_computed = false; /* recompute the cache on the next call */
}

/*
 * ========================================================== String helpers
 */

bool sanitty_utf8_valid(const char *text)
{
    if (text == NULL) return false;

    /* For UTF-8 checks (as opposed to ASCII), can't test against a character
     * without a cast, because characters are signed and in range -128 to 127.
     * UTF-8 bytes have to be cast to unsigned char because we will use the
     * full non-negative integer range to represent UTF-8 character bytes and
     * test byte comparison as unsigned values. */
    const unsigned char *bytes = (const unsigned char *)text;
    size_t i = 0;

    while (bytes[i] != '\0') {
        unsigned char lead = bytes[i];

        if (lead < 0x80) {
            i++;
            continue;
        }

        /* Determine the UTF-8 lead bytes for handling overlong forms.
         * UTF-8 overlong forms are defined as packing a small number into
         * more bytes than it needs and padding with zero bits. For example
         * the '/' character is represented as U+002F but fits into one
         * byte, 0x2F. Each length has a minimum code point and we enforce
         * the checks by looking only at the first two bytes:
         *      Length      At least        Smallest lead / second byte
         *      2           U+0080          C2 80
         *      3           U+0800          E0 A0
         *      4           U+10000         F0 90
         *
         * And the upper limits:
         *      Not allowed       Encoded as            Rule
         *      U+D800 - U+DFFF   ED A0 80 - ED BF BF   2nd byte must be <= 9F
         *      above U+10FFFF    F4 90 ..., F5-FF      2nd byte <= 8F, leads
         *                                              above F4 are invalid.
         *
         * The lead byte gives the length of the character. 0x80-0xBF are
         * continuation bytes, 0xC0 and 0xC1 could only start overlong forms
         * and 0xF5-0xFF would be above U+10FFFF. */
        size_t length = 0;
        if (lead >= 0xC2 && lead <= 0xDF) {
            length = 2;
        } else if (lead >= 0xE0 && lead <= 0xEF) {
            length = 3;
        } else if (lead >= 0xF0 && lead <= 0xF4) {
            length = 4;
        } else {
            return false;
        }

        /* The second byte is a continuation byte (0x80-0xBF), narrowed
         * after four leads: E0 and F0 rule out overlong forms, ED rules
         * out UTF-16 surrogates, F4 rules out code points above U+10FFFF */
        unsigned char lowest = 0x80;
        unsigned char highest = 0xBF;
        if (lead == 0xE0) lowest = 0xA0;
        if (lead == 0xF0) lowest = 0x90;
        if (lead == 0xED) highest = 0x9F;
        if (lead == 0xF4) highest = 0x8F;

        unsigned char second = bytes[i + 1];
        if (second < lowest || second > highest) return false;

        /* Any further bytes are plain continuation bytes: 10xxxxxx. A
         * string that ends too early fails here at its '\0' (or at the
         * second-byte check above), so nothing past the end is read. */
        for (size_t k = 2; k < length; k++) {
            unsigned char next = bytes[i + k];
            if ((next & 0xC0) != 0x80) return false;
        }

        i += length;
    }

    return true;
}

bool sanitty_ascii_valid(const char *text)
{
    if (text == NULL) return false;

    const unsigned char *bytes = (const unsigned char *)text;
    for (size_t i = 0; bytes[i] != '\0'; i++) {
        if (bytes[i] >= 0x80) return false;
    }

    return true;
}

void sanitty_strip_escapes(char *buf)
{
    if (buf == NULL) return;

    size_t read_pos = 0;
    size_t write_pos = 0;

    /* No terminator exists before this position, remember a failed
     * search. We use this to protect against quadratic time attacks,
     * where the program would freeze due to a multi-byte escape
     * sequence trigger (e.g. 8 MB of ESC codes) */
    size_t no_end_before = 0;

    /* Iterate over all possible ANSI ESC (SGR) characters in a sequence
     * and push the buffer past unwanted characters and sequences */
    while (buf[read_pos] != '\0') {
        if (buf[read_pos] != '\033') {
            buf[write_pos] = buf[read_pos];
            write_pos++;
            read_pos++;
            continue;
        }

        /* Check against ranges, bytes outside the allowed range end
         * the sequence so that the outer loop treats it as text */
        read_pos++; /* Advance past ESC */
        char kind = buf[read_pos];

        if (kind == '[') {
            /* CSI ESC sequences (such as color) continuously push
             * the read buffer forward and check the range until the
             * final byte of the range is reached (e.g. 'm' for
             * colors, 'J' for clear screen, etc.) */
            read_pos++;

            while (buf[read_pos] >= 0x20 && buf[read_pos] <= 0x3F) {
                read_pos++;
            }

            if (buf[read_pos] >= 0x40 && buf[read_pos] <= 0x7E) {
                read_pos++;
            }
        } else if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' ||
                   kind == '_') {
            /* String sequences such as OSC, DCS, SOS, PM, APC are
             * those that end with the bell code or ESC backslash.
             * Search the current line to check whether we reach the
             * end of the string, BEL, or the two-byte pairing of
             * ESC with backslash. */

            /* Search for the terminator with a lookahead rather than
             * moving the position we are reading */
            read_pos++;
            size_t end = (read_pos > no_end_before) ? read_pos : no_end_before;

            /* Advance our lookahead to search for NULL or notable
             * control codes */
            while (buf[end] != '\0' && buf[end] != '\a' && buf[end] != '\n' &&
                   !(buf[end] == '\033' && buf[end + 1] == '\\')) {
                end++;
            }

            if (buf[end] == '\a') {
                read_pos = end + 1;
            } else if (buf[end] == '\033') {
                read_pos = end + 2;
            } else {
                /* When undetermined, drop only the introducer, so
                 * that it cannot hide the text after it. This prevents
                 * the quadratic time attacks from floods of sequences */
                no_end_before = end;
            }
        } else {
            /* Handle everything else, such as optional intermediates.
             * For example, a '\033c' for full terminal resets or
             * the '(' character in the sequence ESC ( B) */
            while (buf[read_pos] >= 0x20 && buf[read_pos] <= 0x2F) {
                read_pos++;
            }

            if (buf[read_pos] >= 0x30 && buf[read_pos] <= 0x7E) {
                read_pos++;
            }
        }
    }

    buf[write_pos] = '\0';
}

void sanitty_strip_controls(char *buf)
{
    if (buf == NULL) return;

    size_t read_pos = 0;
    size_t write_pos = 0;

    /* UTF-8 byte reference:
     *   C2-DF  Starts a 2 byte character
     *   E0-EF  Starts a 3 byte character
     *   F0-F4  Starts a 4 byte character
     *   80-BF  Continuation byte, only valid directly after one above */
    while (buf[read_pos] != '\0') {
        unsigned char c = (unsigned char)buf[read_pos];

        if (c < 0x20 || c == 0x7F) {
            /* C0 controls and DEL - keep only tab, newline, and CRLF that
             * are directly before newlines to represent Windows and DOS */

            /* Advance past control bytes, write results for valid bytes */
            bool keep = c == '\t' || c == '\n' ||
                        (c == '\r' && buf[read_pos + 1] == '\n');
            if (keep) {
                buf[write_pos] = buf[read_pos];
                write_pos++;
            }

            read_pos++;
        } else if (c < 0x80) {
            /* All ordinary ASCII text */
            buf[write_pos] = buf[read_pos];
            write_pos++;
            read_pos++;
        } else if (c == 0xC2 && (unsigned char)buf[read_pos + 1] >= 0x80 &&
                   (unsigned char)buf[read_pos + 1] <= 0x9F) {
            /* A C1 control written in UTF-8, skip both bytes */
            read_pos += 2;
        } else if (c >= 0xC2 && c <= 0xF4) {
            /* A UTF-8 lead byte, count how long this character should be
             * via the continuation bytes. When all are present, copy the
             * entire character; otherwise, drop the leading byte */

            /* The nested ternary's psuedo code is: anything under E0 is
             * 2 bytes, and under F0 is 3, otherwise 4 */
            size_t len = (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
            size_t have = 1;

            /* Handle and catch Unicode overlong forms and other edge case
             * situations, leftover bytes from after the check are treated
             * as stray bytes and get dealt with further down in the branch */
            unsigned char next = (unsigned char)buf[read_pos + 1];
            unsigned char lowest = (c == 0xE0)   ? 0xA0
                                   : (c == 0xF0) ? 0x90
                                                 : 0x80;
            unsigned char highest = (c == 0xED)   ? 0x9F
                                    : (c == 0xF4) ? 0x8F
                                                  : 0xBF;

            /* The AND bitmask here is working to verify if the buffer is
             * positioned on a continuation byte (starting with binary 10) */
            while (have < len &&
                   ((unsigned char)buf[read_pos + have] & 0xC0) == 0x80) {
                have++;
            }

            if (have == len && next >= lowest && next <= highest) {
                for (size_t i = 0; i < len; i++) {
                    buf[write_pos] = buf[read_pos];
                    write_pos++;
                    read_pos++;
                }
            } else {
                read_pos++; /* Broken characters drop the lead byte */
            }
        } else {
            /* Stray bytes including raw 8 bit C1 controls */
            read_pos++;
        }
    }

    buf[write_pos] = '\0';
}

/* ASCII-sanitize function operates on an already-rendered buffer, where
 * the write position never reads ahead of the read position. Replace Each
 * contiguous RUN of non-ASCII bytes (anything >= 0x80) with filler or
 * placeholder data when the terminal is not UTF-8 capable, checks every
 * byte of any UTF-8 multi-byte sequence uniformly so a sequence is never
 * half-stripped*/
void sanitty_sanitize_to_ascii(char *buf)
{
    if (buf == NULL) return;

    size_t read_pos = 0;
    size_t write_pos = 0;

    /* Iterate over all possible ASCII characters to ensure c is not out
     * of bounds */
    while (buf[read_pos] != '\0') {
        unsigned char c = (unsigned char)buf[read_pos];

        if (c < 0x80) {
            buf[write_pos] = buf[read_pos];
            write_pos++;
            read_pos++;
        } else {
            while ((unsigned char)buf[read_pos] >= 0x80 &&
                   buf[read_pos] != '\0') {
                read_pos++;
            }

            buf[write_pos] = ' ';
            write_pos++;
        }
    }

    buf[write_pos] = '\0';
}

bool sanitty_color_code_supported(int code, sanitty_color_kind_t kind,
                                  sanitty_color_mode_t mode)
{
    if (code == 0) return true; /* no color requested is always fine */

    if (mode == SANITTY_COLOR_NONE) return false;

    switch (kind) {
    case SANITTY_COLOR_KIND_256:
        return (mode == SANITTY_COLOR_FULL) && (code >= 0 && code <= 255);
    case SANITTY_COLOR_KIND_FG:
        return (code >= 30 && code <= 37) || (code >= 90 && code <= 97);
    case SANITTY_COLOR_KIND_BG:
        return (code >= 40 && code <= 47) || (code >= 100 && code <= 107);
    }

    return false;
}

size_t sanitty_build_sgr(char *out, size_t out_size, const sanitty_opts_t *opts,
                         sanitty_color_mode_t mode)
{
    if (out == NULL || out_size == 0) return 0;
    out[0] = '\0'; /* Every early return leaves this as a valid empty string */
    if (out_size < SANITTY_SGR_BUF_SIZE || opts == NULL) return 0;

    static const struct {
        unsigned int flag;
        int code;
    } style_codes[] = {{SANITTY_STYLE_BOLD, 1},   {SANITTY_STYLE_DIM, 2},
                       {SANITTY_STYLE_ITALIC, 3}, {SANITTY_STYLE_UNDERLINE, 4},
                       {SANITTY_STYLE_BLINK, 5},  {SANITTY_STYLE_REVERSE, 7},
                       {SANITTY_STYLE_STRIKE, 9}};

    if (mode == SANITTY_COLOR_NONE) return 0;

    /* Each byte lands exactly where the last write ended since our
     * snprintf call will move our len variable position forward */
    size_t len = 0;
    len += snprintf(out + len, out_size - len, "\033[");

    /* Handle style codes, for each one that the user provides we append it
     * to our output buffer as part of building the ANSI sequence. The table
     * defined above performs resolution between the styles and the real
     * ANSI SGR codes that we need. The core logic is "check what .style the
     * caller actually provided, then perform the logical bitwise AND to
     * enable what they provided matches the current iterate option */
    for (size_t i = 0; i < sizeof(style_codes) / sizeof(style_codes[0]); i++) {
        if (opts->style & style_codes[i].flag) {
            len +=
                snprintf(out + len, out_size - len, "%d;", style_codes[i].code);
        }
    }

    /* Handle colors, where we prefer 256 but use basic as the fallback. We
     * explicitly skip 0 because this represents the SGR color reset code */
    /* Foreground colors */
    if (opts->fg_color_256 != 0 &&
        sanitty_color_code_supported(opts->fg_color_256, SANITTY_COLOR_KIND_256,
                                     mode)) {
        len +=
            snprintf(out + len, out_size - len, "38;5;%d;", opts->fg_color_256);
    } else if (opts->fg_color != 0 &&
               sanitty_color_code_supported(opts->fg_color,
                                            SANITTY_COLOR_KIND_FG, mode)) {
        len += snprintf(out + len, out_size - len, "%d;", opts->fg_color);
    }

    /* Background colors */
    if (opts->bg_color_256 != 0 &&
        sanitty_color_code_supported(opts->bg_color_256, SANITTY_COLOR_KIND_256,
                                     mode)) {
        len +=
            snprintf(out + len, out_size - len, "48;5;%d;", opts->bg_color_256);
    } else if (opts->bg_color != 0 &&
               sanitty_color_code_supported(opts->bg_color,
                                            SANITTY_COLOR_KIND_BG, mode)) {
        len += snprintf(out + len, out_size - len, "%d;", opts->bg_color);
    }

    /* If len is 2, then only an ESC was written which would only cause a
     * reset, so we clean the buffer and return the 'emit nothing' code (0) */
    if (len == 2) {
        out[0] = '\0';
        return 0;
    }

    /* Overwrite the last ';' character with 'm', since 'm' is the actual
     * color sequence terminator or identifier */
    out[len - 1] = 'm';
    return len;
}

/*
 * ================================================================ Printing
 */

/**
 * @brief Prints SGR codes 0-108, each in its own style, ten per line.
 * @param out The stream.
 * @par Callers
 *      sanitty.c: printty_color_chart()
 */
static void print_sgr_table(FILE *out)
{
    for (int i = 0; i <= 108; i++) {
        fprintf(out, "\033[%dm %3d\033[m", i, i);
        if (i % 10 == 9 || i == 108) fputc('\n', out);
    }
}

/**
 * @brief Prints the 256-color palette, twenty per line.
 * @param out        The stream.
 * @param sgr_prefix 38 for foreground colors, 48 for background colors.
 * @par Callers
 *      sanitty.c: printty_color_chart()
 */
static void print_xterm256_table(FILE *out, int sgr_prefix)
{
    for (int i = 0; i <= 255; i++) {
        fprintf(out, "\033[%d;5;%dm%-3d \033[m", sgr_prefix, i, i);
        if (i % 20 == 19 || i == 255) fputc('\n', out);
    }
}

void printty_color_chart(FILE *stream)
{
    FILE *out = resolve_stream(stream);

    if (color_mode_for(out) == SANITTY_COLOR_NONE) {
        fputs("Color is not available\n", out);
        return;
    }

    print_sgr_table(out);

    if (color_mode_for(out) == SANITTY_COLOR_FULL) {
        fputc('\n', out);
        print_xterm256_table(out, 38);
        fputc('\n', out);
        print_xterm256_table(out, 48);
    }
}

/* Write exactly n bytes and add them to running total. Returns false on a
 * short write (disk full, closed pipe) so the caller can stop and report -1 */
/**
 * @brief Writes exactly n bytes and adds them to a running total.
 * @param stream The stream.
 * @param buf    The bytes.
 * @param n      How many; 0 writes nothing.
 * @param total  The running total, increased by n on success.
 * @return false when fewer than n bytes were written.
 * @par Callers
 *      sanitty.c: emit_scoped(), vprintty()
 */
static bool write_counted(FILE *stream, const char *buf, size_t n,
                          size_t *total)
{
    if (n == 0) return true;
    if (fwrite(buf, 1, n, stream) != n) return false;
    *total += n;
    return true;
}

/* No delimiter in the line -> fall back to full
 * The reset goes before any trailing newlines (final newline only)?
 * The space after a delimiter stays uncolored */
/**
 * @brief Writes one finished line with its color applied to the part the
 *        scope chooses: the whole line, the label up to and including the
 *        delimiter, or the text after it. The reset goes before a single
 *        trailing newline.
 * @param stream    The stream.
 * @param line      The text, already formatted and cleaned.
 * @param sgr       The escape sequence that starts the color and style.
 * @param scope     Which part to color; an unknown value means the whole
 *                  line, and so does a line without the delimiter.
 * @param delimiter The label separator.
 * @return The number of bytes written, or -1 when a write fails.
 * @par Callers
 *      sanitty.c: vprintty()
 */
static int emit_scoped(FILE *stream, const char *line, const char *sgr,
                       sanitty_scope_t scope, char delimiter)
{
    size_t line_len = strlen(line);
    bool has_newline = (line_len > 0 && line[line_len - 1] == '\n');
    size_t body_len = has_newline ? line_len - 1 : line_len;

    if (scope != SANITTY_SCOPE_LABEL && scope != SANITTY_SCOPE_TEXT)
        scope = SANITTY_SCOPE_FULL;

    size_t label_end = 0;
    size_t text_start = 0;
    if (scope != SANITTY_SCOPE_FULL) {
        const char *delim = strchr(line, delimiter);
        if (delim == NULL || (size_t)(delim - line) >= body_len) {
            scope = SANITTY_SCOPE_FULL;
        } else {
            label_end = (size_t)(delim - line) + 1;
            text_start = label_end;
            if (line[text_start] == ' ') text_start++;
        }
    }

    size_t sgr_len = strlen(sgr);
    size_t reset_len = sizeof(SGR_RESET) - 1;
    size_t total = 0;
    bool ok = true;

    switch (scope) {
    case SANITTY_SCOPE_FULL:
        ok = write_counted(stream, sgr, sgr_len, &total) &&
             write_counted(stream, line, body_len, &total) &&
             write_counted(stream, SGR_RESET, reset_len, &total);
        break;
    case SANITTY_SCOPE_LABEL:
        ok = write_counted(stream, sgr, sgr_len, &total) &&
             write_counted(stream, line, label_end, &total) &&
             write_counted(stream, SGR_RESET, reset_len, &total) &&
             write_counted(stream, line + label_end, body_len - label_end,
                           &total);
        break;
    case SANITTY_SCOPE_TEXT:
        ok = write_counted(stream, line, text_start, &total) &&
             write_counted(stream, sgr, sgr_len, &total) &&
             write_counted(stream, line + text_start, body_len - text_start,
                           &total) &&
             write_counted(stream, SGR_RESET, reset_len, &total);
        break;
    }

    if (ok && has_newline) ok = write_counted(stream, "\n", 1, &total);

    if (!ok || total > INT_MAX) return -1;
    return (int)total;
}

int vprintty(const char *fmt, sanitty_opts_t opts, va_list args)
{
    if (fmt == NULL) return -1;

    FILE *stream = (opts.stream != NULL) ? opts.stream : stdout;
    char delimiter = (opts.delimiter != '\0') ? opts.delimiter : ':';

    /* Measure the size / length of variable arguments using a copy buffer */
    va_list args_copy; /* declare a second, empty bookmark */
    va_copy(args_copy, args);
    int msg_len = vsnprintf(NULL, 0, fmt, args_copy);
    va_end(args_copy);

    /* Determine message length, alloc buffer for variable args, and write
     * them into the buffer */
    if (msg_len < 0) return -1;

    char *msg = malloc((size_t)msg_len + 1);
    if (msg == NULL) return -1;

    vsnprintf(msg, (size_t)msg_len + 1, fmt, args);

    char *line = msg;
    if (opts.label != NULL && opts.label[0] != '\0') {
        /* Add in extra size for the delimiter and space characters */
        size_t line_len = strlen(opts.label) + 2 + (size_t)msg_len;
        line = malloc(line_len + 1);
        if (line == NULL) {
            free(msg);
            return -1;
        }

        snprintf(line, line_len + 1, "%s%c %s", opts.label, delimiter, msg);
        free(msg);
    }

    sanitty_color_mode_t mode = color_mode_for(stream);
    if (!opts.allow_escapes || mode == SANITTY_COLOR_NONE) {
        /* Order matters here, to avoid stripping control codes and
         * leaving half of an escape sequence intact as plain text */
        sanitty_strip_escapes(line);
        sanitty_strip_controls(line);
    }

    if (!sanitty_utf8_enabled()) {
        sanitty_sanitize_to_ascii(line);
    }

    /* We use a fixed buffer because the maximum size when combining all
     * possible color codes will never reach above 64 bytes, no need for
     * dynamic alloc here. */
    char sgr[SANITTY_SGR_BUF_SIZE];
    size_t sgr_len = sanitty_build_sgr(sgr, sizeof(sgr), &opts, mode);
    int written;

    if (sgr_len == 0) {
        size_t total = 0;
        bool ok = write_counted(stream, line, strlen(line), &total);
        written = (ok && total <= INT_MAX) ? (int)total : -1;
    } else {
        written = emit_scoped(stream, line, sgr, opts.color_scope, delimiter);
    }

    free(line);
    return written;
}

int printty(const char *fmt, sanitty_opts_t opts, ...)
{
    va_list args; /* Creates the bookmark variable */
    va_start(args, opts);
    int written = vprintty(fmt, opts, args);
    va_end(args);
    return written;
}

static int print_level(const char *label, FILE *stream, int color,
                       unsigned int style, const char *fmt, va_list args)
    SANITTY_PRINTF_FMT(5, 0);

/**
 * @brief printty() with a fixed label, stream, color and style, coloring
 *        only the label: the body of the printty_*() wrappers.
 * @param label  The label, e.g. "warning".
 * @param stream The stream; NULL means stdout.
 * @param color  A basic foreground color code.
 * @param style  SANITTY_STYLE_* flags.
 * @param fmt    A printf-style format string.
 * @param args   The format arguments.
 * @return The same as printty().
 * @par Callers
 *      sanitty.c: printty_info(), printty_waiting(), printty_hint(),
 *      printty_warning(), printty_error(), printty_debug()
 */
static int print_level(const char *label, FILE *stream, int color,
                       unsigned int style, const char *fmt, va_list args)
{
    sanitty_opts_t opts = {0};
    opts.label = label;
    opts.stream = stream;
    opts.fg_color = color;
    opts.style = style;
    opts.color_scope = SANITTY_SCOPE_LABEL;
    return vprintty(fmt, opts, args);
}

int printty_info(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int written = print_level("info", NULL, 36, SANITTY_STYLE_BOLD, fmt, args);
    va_end(args);
    return written;
}

int printty_waiting(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int written =
        print_level("wait", stderr, 97,
                    SANITTY_STYLE_BOLD | SANITTY_STYLE_BLINK, fmt, args);
    va_end(args);
    return written;
}

int printty_hint(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int written =
        print_level("hint", stderr, 95, SANITTY_STYLE_BOLD, fmt, args);
    va_end(args);
    return written;
}

int printty_warning(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int written =
        print_level("warning", stderr, 33, SANITTY_STYLE_BOLD, fmt, args);
    va_end(args);
    return written;
}

int printty_error(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    int written =
        print_level("error", stderr, 31, SANITTY_STYLE_BOLD, fmt, args);
    va_end(args);
    return written;
}

int printty_debug(const char *fmt, ...)
{
    if (!debug_enabled) return 0;

    va_list args;
    va_start(args, fmt);
    int written =
        print_level("[debug]", stderr, 90, SANITTY_STYLE_BOLD, fmt, args);
    va_end(args);
    return written;
}

void sanitty_set_debug(bool enabled)
{
    debug_enabled = enabled;
}
