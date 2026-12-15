/**
 * @file output.c
 * @brief Prints the database layer's JSON as styled text or as JSON, and
 *        keeps the run's output settings (--json, --include-null, --units).
 *        See output.h.
 *
 * Every piece of text that came from the database is printed through
 * printty(), which removes terminal control characters.
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <ctype.h>

#include "output.h"
#include "style.h"
#include "../vendor/metrimp.h"

/** @brief The widest a list cell gets, in bytes, before it is cut with "...".
 */
#define CELL_MAX 40

/** @brief How a field's value is shown in the detail view (print_field()). */
typedef enum {
    FORMAT_PLAIN = 0, /* No special formatting */
    FORMAT_YES_NO, /* Display 'yes' or 'no' for booleans */
    FORMAT_YEARS, /* Display 'year' or 'years' for age and time measurements */
    FORMAT_MONTHS, /* Convert integer months to readable string names */
    FORMAT_SPEED, /* Display appropriate measurement units */
    FORMAT_WEIGHT, /* Display appropriate measurement units */
    FORMAT_LENGTH, /* Stored in centimeters, shows as cm and/or inches */
    FORMAT_TEMPERATURE, /* Stored in Celsius, shows as °C and/or °F */
    FORMAT_DEPTH, /* Stored in meters, shows as m and/or ft */
    FORMAT_LURE_WEIGHT, /* Stored in grams, shows as g and/or oz */
    FORMAT_IMAGE, /* {"filename", "mime", ...} shows as name (type) */
    FORMAT_PHOTOS, /* A list of images, one line each */
    FORMAT_GEO /* A list of areas, one line each */
} format_t;

/** @brief One field that is not shown as plain text, and how it is shown. */
typedef struct {
    const char *key; /**< the field name */
    format_t format; /**< how it is shown */
} field_format_t;

/**
 * @brief The fields with a special display, by name, for every table (a
 *        name means the same thing wherever it appears). Fields not listed
 *        are FORMAT_PLAIN.
 */
static const field_format_t FIELD_FORMATS[] = {
    {"caught_from_land", FORMAT_YES_NO},
    {"lifespan", FORMAT_YEARS},
    {"active_months", FORMAT_MONTHS},
    {"speed_min", FORMAT_SPEED},
    {"speed_max", FORMAT_SPEED},
    {"common_weight_min", FORMAT_WEIGHT},
    {"common_weight_max", FORMAT_WEIGHT},
    {"common_length_min", FORMAT_LENGTH},
    {"common_length_max", FORMAT_LENGTH},
    {"record_weight", FORMAT_WEIGHT},
    {"record_length", FORMAT_LENGTH},
    {"water_temp_min", FORMAT_TEMPERATURE},
    {"water_temp_max", FORMAT_TEMPERATURE},
    {"depth_min", FORMAT_DEPTH},
    {"depth_max", FORMAT_DEPTH},
    /* lures */
    {"weight_min", FORMAT_LURE_WEIGHT},
    {"weight_max", FORMAT_LURE_WEIGHT},
    {"running_depth_min", FORMAT_DEPTH},
    {"running_depth_max", FORMAT_DEPTH},
    /* rods */
    {"rod_length_min", FORMAT_LENGTH},
    {"rod_length_max", FORMAT_LENGTH},
    {"lure_weight_min", FORMAT_LURE_WEIGHT},
    {"lure_weight_max", FORMAT_LURE_WEIGHT},
    {"line_test_min", FORMAT_WEIGHT},
    {"line_test_max", FORMAT_WEIGHT},
    {"leader_test", FORMAT_WEIGHT},
    /* every owner of images */
    {"thumbnail", FORMAT_IMAGE},
    {"primary_photo", FORMAT_IMAGE},
    {"photos", FORMAT_PHOTOS},
    {"geo", FORMAT_GEO}};

/** @brief The number of rows in FIELD_FORMATS. */
#define FIELD_FORMATS_COUNT (sizeof(FIELD_FORMATS) / sizeof(FIELD_FORMATS[0]))

static output_unit_t units_mode =
    OUTPUT_UNITS_METRIC; /**< set once by main() from --units */
static bool json_mode = false; /**< set once by main() from --json */
static bool include_null = false; /**< set once by main() from --include-null */

/**
 * @brief Tells whether a value has nothing to show.
 * @param value Any JSON value; may be NULL.
 * @return true for NULL, null, "" and [].
 * @par Callers
 *      output.c: print_detail_fields(), output.c: value_to_text()
 */
static bool is_empty(const cJSON *value)
{
    if (value == NULL || cJSON_IsNull(value)) return true;
    if (cJSON_IsString(value)) return value->valuestring[0] == '\0';
    if (cJSON_IsArray(value)) return cJSON_GetArraySize(value) == 0;
    return false;
}

/**
 * @brief Cuts a table cell to a width, ending it with "..." when it was
 *        longer.
 *
 * Works in bytes: a UTF-8 character may be cut in the middle, and wide
 * characters make the column look narrower than it is.
 *
 * @param text      The cell text, changed in place.
 * @param max_width The most bytes to keep (more than 3).
 * @par Callers
 *      output.c: output_fish_list()
 */
static void fit_cell(char *text, size_t max_width)
{
    if (strlen(text) > max_width && max_width > 3) {
        strcpy(text + max_width - 3, "...");
    }
}

/**
 * @brief Turns a field name into a label: "common_name" -> "Common name".
 * @param key      The field name.
 * @param out      Receives the label (cut to fit).
 * @param out_size The size of @p out.
 * @par Callers
 *      output.c: output_fish_list(), output.c: print_detail_fields(),
 *      output.c: print_object()
 */
static void key_to_label(const char *key, char *out, size_t out_size)
{
    size_t i = 0;
    for (; key[i] != '\0' && i + 1 < out_size; i++) {
        char c = key[i] == '_' ? ' ' : key[i];
        out[i] = (i == 0) ? (char)toupper((unsigned char)c) : c;
    }

    out[i] = '\0';
}

/**
 * @brief The display format of a field, from FIELD_FORMATS.
 * @param key The field name.
 * @return Its format, or FORMAT_PLAIN when it is not listed.
 * @par Callers
 *      output.c: print_field()
 */
static format_t format_for(const char *key)
{
    for (size_t i = 0; i < FIELD_FORMATS_COUNT; i++) {
        if (strcmp(FIELD_FORMATS[i].key, key) == 0) {
            return FIELD_FORMATS[i].format;
        }
    }

    return FORMAT_PLAIN;
}

/**
 * @brief Writes a value as the plain text of one table cell: a string as
 *        is, a number with %g, an image as its file name, a list joined
 *        with ", " (as many items as fit).
 * @param value    The value; empty values give "".
 * @param out      Receives the text.
 * @param out_size The size of @p out.
 * @par Callers
 *      output.c: cell_to_text()
 */
static void value_to_text(const cJSON *value, char *out, size_t out_size)
{
    out[0] = '\0';
    if (is_empty(value)) return;

    if (cJSON_IsString(value)) {
        snprintf(out, out_size, "%s", value->valuestring);
    } else if (cJSON_IsNumber(value)) {
        snprintf(out, out_size, "%g", value->valuedouble);
    } else if (cJSON_IsObject(value)) {
        /* An image, its file name */
        const cJSON *name = cJSON_GetObjectItemCaseSensitive(value, "filename");
        if (cJSON_IsString(name)) {
            snprintf(out, out_size, "%s", name->valuestring);
        }
    } else if (cJSON_IsArray(value)) {
        const cJSON *item = NULL;
        size_t used = 0;

        cJSON_ArrayForEach(item, value)
        {
            /* The buffer here only needs to support small single words
             * and (usually) never significantly long strings of text. For
             * example, 'worms', 'minnows', etc. */
            char part[256];

            if (cJSON_IsString(item)) {
                snprintf(part, sizeof(part), "%s", item->valuestring);
            } else if (cJSON_IsNumber(item)) {
                snprintf(part, sizeof(part), "%g", item->valuedouble);
            } else {
                continue;
            }

            int n = snprintf(out + used, out_size - used, "%s%s",
                             used > 0 ? ", " : "", part);

            /* Handle when out is full already */
            if (n < 0 || (size_t)n >= out_size - used) {
                break;
            } else {
                used += (size_t)n;
            }
        }
    }
}

/**
 * @brief The text of one cell of a list: one row's value for one column,
 *        or "null" for a missing or null value with --include-null.
 * @param row      One row object.
 * @param column   The column (field name).
 * @param out      Receives the text.
 * @param out_size The size of @p out.
 * @par Callers
 *      output.c: output_fish_list()
 */
static void cell_to_text(const cJSON *row, const char *column, char *out,
                         size_t out_size)
{
    /* An image shows its file name (value_to_text), never its data */
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(row, column);

    if (include_null && (value == NULL || cJSON_IsNull(value))) {
        snprintf(out, out_size, "%s", "null");
        return;
    }

    value_to_text(value, out, out_size);
}

/**
 * @brief Prints a plain value in the theme: strings and numbers, and lists
 *        of them separated by ", " (other members of a list are skipped).
 * @param value The value to print.
 * @par Callers
 *      output.c: print_field(), output.c: print_measure(),
 *      output.c: print_months(), output.c: print_object()
 */
static void print_value(const cJSON *value)
{
    if (cJSON_IsString(value)) {
        printty("%s", STYLE.value, value->valuestring);
    } else if (cJSON_IsNumber(value)) {
        printty("%g", STYLE.alt_value, value->valuedouble);
    } else if (cJSON_IsArray(value)) {
        bool first = true;
        const cJSON *item = NULL;
        cJSON_ArrayForEach(item, value)
        {
            if (!cJSON_IsString(item) && !cJSON_IsNumber(item)) continue;
            if (!first) printty(", ", STYLE.value);
            print_value(item);
            first = false;
        }
    }
}

/**
 * @brief Prints every member of an object as aligned "Label  value" lines
 *        (used for 'meta').
 * @param object A flat JSON object.
 * @par Callers
 *      output.c: output_metadata()
 */
static void print_object(const cJSON *object)
{
    char label[128];
    int width = 0;
    const cJSON *member = NULL;

    cJSON_ArrayForEach(member, object)
    {
        int len = (int)strlen(member->string);
        if (len > width) width = len;
    }

    cJSON_ArrayForEach(member, object)
    {
        key_to_label(member->string, label, sizeof(label));
        printty("  %-*s  ", STYLE.label, width, label);
        print_value(member);
        printty("\n", (sanitty_opts_t){0});
    }
}

static int converted_decimals(double value)
{
    /* Get the absolute value of the size */
    double size = value < 0 ? -value : value;
    if (size == 0) return 0;
    if (size >= 100) return 0;
    if (size >= 10) return 1;
    if (size >= 1) return 2;
    return 3;
}

/**
 * @brief Prints a stored measurement in the --units mode: the stored
 *        (metric) value, the converted (imperial) value with one decimal,
 *        or both separated by " | ".
 *
 * A value that is not a number is printed as it is; a unit metrimp cannot
 * convert is printed in its stored unit only.
 *
 * @param field     The value.
 * @param stored    The unit the database stores it in.
 * @param alternate The unit to convert to for imperial output.
 * @par Callers
 *      output.c: print_field()
 */
static void print_measure(const cJSON *field, metrimp_unit_t stored,
                          metrimp_unit_t alternate)
{
    if (field == NULL) return;

    if (!cJSON_IsNumber(field)) {
        print_value(field);
        return;
    }

    const char *stored_symbol = metrimp_symbol(stored);
    const char *alt_symbol = metrimp_symbol(alternate);
    double value = field->valuedouble;
    double converted = 0.0;
    bool ok = stored_symbol != NULL && alt_symbol != NULL &&
              metrimp_convert(value, stored, alternate, &converted);

    if (!ok) {
        if (stored_symbol != NULL) {
            printty("%g", STYLE.alt_value, value);
            printty(" %s", STYLE.value, stored_symbol);
            return;
        }

        print_value(field);
        return;
    }

    switch (units_mode) {
    case OUTPUT_UNITS_METRIC:
        printty("%g ", STYLE.alt_value, value);
        printty("%s", STYLE.value, stored_symbol);
        break;
    case OUTPUT_UNITS_IMPERIAL:
        printty("%.*f ", STYLE.alt_value, converted_decimals(converted),
                converted);
        printty("%s", STYLE.value, alt_symbol);
        break;
    case OUTPUT_UNITS_BOTH:
        printty("%g ", STYLE.alt_value, value);
        printty("%s", STYLE.value, stored_symbol);
        printty(" | ", STYLE.label);
        printty("%.*f ", STYLE.alt_value, converted_decimals(converted),
                converted);
        printty("%s", STYLE.value, alt_symbol);
        break;
    default:
        printty("%g ", STYLE.alt_value, value);
        printty("%s", STYLE.value, stored_symbol);
        break;
    }
}

/**
 * @brief Prints a list of month numbers as names ("March, April"), "all
 *        year" for all twelve, or "none" for an empty list.
 * @param field A JSON list of month numbers 1-12 (others are skipped).
 * @par Callers
 *      output.c: print_field()
 */
static void print_months(const cJSON *field)
{
    if (field == NULL) return;

    if (!cJSON_IsArray(field)) {
        print_value(field);
        return;
    }

    /* bit 0 = January ... bit 11 = December */
    static const char *const MONTH_NAMES[12] = {
        "January", "February", "March",     "April",   "May",      "June",
        "July",    "August",   "September", "October", "November", "December"};

    /*
    static const char *const MONTH_NAMES_SHORT[12] = {
        "Jan", "Feb", "Mar", "Apr",
        "May", "June", "July", "Aug",
        "Sep", "Oct", "Nov", "Dec"
    };
    */

    int count = cJSON_GetArraySize(field);
    if (count == 0) {
        printty("none", (sanitty_opts_t){
                            .fg_color_256 = LIBREFISH_PALETTE_DEFAULT_RED_256,
                            .fg_color = LIBREFISH_PALETTE_DEFAULT_RED});
        return;
    }

    if (count == 12) {
        printty("all year",
                (sanitty_opts_t){
                    .fg_color_256 = LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN_256,
                    .fg_color = LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN});
        return;
    }

    bool first = true;
    const cJSON *item = NULL;

    cJSON_ArrayForEach(item, field)
    {
        if (!cJSON_IsNumber(item) || item->valueint < 1 ||
            item->valueint > 12) {
            continue;
        }

        if (!first) printty(", ", STYLE.value);

        /* Month 1 at index of 0, set index back 1 */
        printty("%s", STYLE.value, MONTH_NAMES[item->valueint - 1]);
        first = false;
    }
}

/**
 * @brief Prints an image as its file name and type: "bass.png (image/png)".
 * @param image An image object {"filename", "mime", ...}; its data is never
 *              printed.
 * @par Callers
 *      output.c: print_field(), output.c: print_photos()
 */
static void print_image(const cJSON *image)
{
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(image, "filename");
    const cJSON *mime = cJSON_GetObjectItemCaseSensitive(image, "mime");

    printty("%s", STYLE.value,
            cJSON_IsString(name) ? name->valuestring : "(no name)");
    if (cJSON_IsString(mime)) printty(" (%s)", STYLE.dim, mime->valuestring);
}

/**
 * @brief Prints the number of photos, then one indented line per photo:
 *        its name, type and caption.
 * @param photos A JSON list of image objects.
 * @par Callers
 *      output.c: print_field()
 */
static void print_photos(const cJSON *photos)
{
    printty("%d", STYLE.alt_value, cJSON_GetArraySize(photos));

    const cJSON *photo = NULL;
    cJSON_ArrayForEach(photo, photos)
    {
        printty("\n    ", (sanitty_opts_t){0});
        print_image(photo);

        const cJSON *caption =
            cJSON_GetObjectItemCaseSensitive(photo, "caption");
        if (cJSON_IsString(caption)) {
            printty("  %s", STYLE.value, caption->valuestring);
        }
    }
}

/**
 * @brief Prints the number of geo areas, then one indented line per area:
 *        "41.3, -72.1  within 5000 m  Long Island Sound (US)".
 * @param areas A JSON list of geo area objects.
 * @par Callers
 *      output.c: print_field()
 */
static void print_geo(const cJSON *areas)
{
    printty("%d", STYLE.alt_value, cJSON_GetArraySize(areas));

    const cJSON *area = NULL;
    cJSON_ArrayForEach(area, areas)
    {
        const cJSON *lat = cJSON_GetObjectItemCaseSensitive(area, "latitude");
        const cJSON *lon = cJSON_GetObjectItemCaseSensitive(area, "longitude");
        const cJSON *radius =
            cJSON_GetObjectItemCaseSensitive(area, "radius_meters");
        const cJSON *label = cJSON_GetObjectItemCaseSensitive(area, "label");
        const cJSON *country =
            cJSON_GetObjectItemCaseSensitive(area, "country");

        printty("\n    ", (sanitty_opts_t){0});
        if (cJSON_IsNumber(lat) && cJSON_IsNumber(lon)) {
            printty("%g, %g", STYLE.alt_value, lat->valuedouble,
                    lon->valuedouble);
        }

        if (cJSON_IsNumber(radius)) {
            printty("  within %g m", STYLE.dim, radius->valuedouble);
        }

        if (cJSON_IsString(label)) {
            printty("  %s", STYLE.value, label->valuestring);
        }

        if (cJSON_IsString(country)) {
            printty(" (%s)", STYLE.dim, country->valuestring);
        }
    }
}

/**
 * @brief Prints one field's value in the display format its name calls for
 *        (yes/no, months, measurements, images, photos, geo areas, or plain).
 *
 * Numbers get the alternate color and words the value color, decided by
 * how the value is shown rather than how it is stored (months are stored
 * as numbers but shown as words).
 *
 * @param field The field (its name is field->string).
 * @par Callers
 *      output.c: print_detail_fields()
 */
static void print_field(const cJSON *field)
{
    const char *key = field->string;

    if (cJSON_IsNull(field)) {
        printty("null", STYLE.dim);
        return;
    }

    /* Integer and numerical data gets an alternate color from string data,
     * based on the output display type (not the original data type, e.g.
     * 'months' is displayed as strings rather than integers) */
    switch (format_for(key)) {
    case FORMAT_YES_NO:
        if (cJSON_IsNumber(field)) {
            if (field->valuedouble != 0) {
                printty("yes",
                        (sanitty_opts_t){
                            .fg_color_256 =
                                LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN_256,
                            .fg_color = LIBREFISH_PALETTE_DEFAULT_LIGHTGREEN});
            } else {
                printty("no",
                        (sanitty_opts_t){
                            .fg_color_256 = LIBREFISH_PALETTE_DEFAULT_RED_256,
                            .fg_color = LIBREFISH_PALETTE_DEFAULT_RED});
            }
        } else {
            print_value(field);
        }

        break;
    case FORMAT_YEARS:
        print_value(field);

        if (cJSON_IsNumber(field)) {
            if (field->valuedouble == 1) {
                printty(" year", STYLE.value);
            } else {
                printty(" years", STYLE.value);
            }
        }

        break;
    case FORMAT_MONTHS:
        print_months(field);
        break;
    case FORMAT_SPEED:
        print_measure(field, METRIMP_UNIT_KILOMETERS_PER_HOUR,
                      METRIMP_UNIT_MILES_PER_HOUR);
        break;
    case FORMAT_WEIGHT:
        print_measure(field, METRIMP_UNIT_KILOGRAM, METRIMP_UNIT_POUND);
        break;
    case FORMAT_LENGTH:
        print_measure(field, METRIMP_UNIT_CENTIMETER, METRIMP_UNIT_INCH);
        break;
    case FORMAT_TEMPERATURE:
        print_measure(field, METRIMP_UNIT_CELSIUS, METRIMP_UNIT_FAHRENHEIT);
        break;
    case FORMAT_DEPTH:
        print_measure(field, METRIMP_UNIT_METER, METRIMP_UNIT_FOOT);
        break;
    case FORMAT_LURE_WEIGHT:
        print_measure(field, METRIMP_UNIT_GRAM, METRIMP_UNIT_OUNCE);
        break;
    case FORMAT_IMAGE:
        if (cJSON_IsObject(field)) {
            print_image(field);
        } else {
            print_value(field);
        }

        break;
    case FORMAT_PHOTOS:
        if (cJSON_IsArray(field)) {
            print_photos(field);
        } else {
            print_value(field);
        }

        break;
    case FORMAT_GEO:
        if (cJSON_IsArray(field)) {
            print_geo(field);
        } else {
            print_value(field);
        }

        break;
    case FORMAT_PLAIN:
        print_value(field);
        break;
    default:
        print_value(field);
        break;
    }
}

bool output_json(const cJSON *item)
{
    char *text = cJSON_Print(item);
    if (text == NULL) return false;

    /* unfiltered JSON gets displayed */
    fputs(text, stdout);
    fputc('\n', stdout);
    cJSON_free(text);
    return true;
}

void output_tables(const cJSON *tables)
{
    if (tables == NULL) return;

    const cJSON *table = NULL;
    cJSON_ArrayForEach(table, tables)
    {
        if (cJSON_IsString(table)) {
            printty("  %s\n", STYLE.value, table->valuestring);
        }
    }
}

void output_fields(const cJSON *fields)
{
    if (fields == NULL) return;

    int width = 0;
    const cJSON *field = NULL;

    cJSON_ArrayForEach(field, fields)
    {
        const cJSON *entry = field->child; /* the one "name": "TYPE" */
        if (entry != NULL && (int)strlen(entry->string) > width) {
            width = (int)strlen(entry->string);
        }
    }

    cJSON_ArrayForEach(field, fields)
    {
        const cJSON *entry = field->child;
        if (entry == NULL || !cJSON_IsString(entry)) continue;

        printty("  %-*s  ", STYLE.label, width, entry->string);
        printty("%s\n", STYLE.dim, entry->valuestring);
    }
}

/**
 * @brief Prints every field of an entry as aligned "Label  value" lines,
 *        except the ones already in the heading and, without
 *        --include-null, the empty ones.
 * @param object The entry.
 * @param skip_a A field already shown in the heading, or NULL.
 * @param skip_b Another one, or NULL.
 * @par Callers
 *      output.c: output_entity_detail(), output.c: output_fish_detail()
 */
static void print_detail_fields(const cJSON *object, const cJSON *skip_a,
                                const cJSON *skip_b)
{
    /* Determine the width of the longest field and value for printing */
    int width = 0;
    const cJSON *field = NULL;
    cJSON_ArrayForEach(field, object)
    {
        if (field == skip_a || field == skip_b) continue;
        if (is_empty(field) && !include_null) continue;

        const char *entry = field->string; /* Never null, no check */
        int len = (int)strlen(entry);
        if (len > width) width = len;
    }

    char label_text[128];
    cJSON_ArrayForEach(field, object)
    {
        if (field == skip_a || field == skip_b) continue;
        if (is_empty(field) && !include_null) continue;
        if (strcmp(field->string, "sources") == 0) continue;

        /* Normally, sanitty printty label scope colors only up to the
         * default ':' delimiter, but in this case there is no ':', so
         * the SANITTY_SCOPE_LABEL falls back to actually being
         * SANITTY_SCOPE_FULL, which also works fine here, so it is
         * left alone. */
        key_to_label(field->string, label_text, sizeof(label_text));
        printty("  %-*s  ", STYLE.label, width, label_text);
        print_field(field);
        printty("\n", (sanitty_opts_t){0});
    }
}

/**
 * @brief Prints one image's base64 data as a marked block, for a helper
 *        such as librefish-img.py to turn into rendered terminal art:
 *
 *        -----BEGIN TERMINAL IMAGE <role> <mime> <filename>-----
 *        <base64, 76 characters per line>
 *        -----END TERMINAL IMAGE-----
 *
 * Only images that carry data (--include-images) have a base64 member,
 * so without '-I' this prints nothing. Base64 is safe for any terminal
 * and the raw bytes are never printed to the terminal or any output
 * stream.
 *
 * @param role Role in database table, like "thumbnail", "primary_photo" ...
 * @param image The image object or NULL.
 */
static void print_image_block(const char *role, const cJSON *image)
{
    if (role == NULL) return;

    const cJSON *data = cJSON_GetObjectItemCaseSensitive(image, "base64");
    if (!cJSON_IsString(data)) return;

    const cJSON *mime = cJSON_GetObjectItemCaseSensitive(image, "mime");
    const cJSON *name = cJSON_GetObjectItemCaseSensitive(image, "filename");
    /* sanitty_opts_t plain = {0}; */

    printty("-----BEGIN TERMINAL IMAGE %s %s %s-----\n", STYLE.dim, role,
            cJSON_IsString(mime) ? mime->valuestring : "unknown",
            cJSON_IsString(name) ? name->valuestring : "unnamed");

    /* 76 characters per line, as base64 is usually wrapped due to the
     * fact that long single line strings could upset certain terminals
     * or pipes and pagers. */
    const char *text = data->valuestring;
    size_t length = strlen(text);
    for (size_t i = 0; i < length; i += 76) {
        printty("%.*s\n", STYLE.dim, 76, text + i);
    }

    printty("-----END TERMINAL IMAGE-----\n\n", STYLE.dim);
}

void output_fish_detail(const cJSON *fish)
{
    if (fish == NULL) return;

    /* When the include-images flag is set for non-JSON mode, display the
     * base64 thumbnail on top of the fish data. This can be passed to any
     * type of supplied or customer helper script to decode the image data
     * and display it with a terminal-based image rendering program. */
    print_image_block("thumbnail",
                      cJSON_GetObjectItemCaseSensitive(fish, "thumbnail"));

    /* Headings display without indentation for readability */
    const cJSON *common = cJSON_GetObjectItem(fish, "common_name");
    const cJSON *scientific = cJSON_GetObjectItem(fish, "scientific_name");

    if (cJSON_IsString(common) && cJSON_IsString(scientific)) {
        printty("%s  (%s)\n", STYLE.heading, common->valuestring,
                scientific->valuestring);
    }

    print_detail_fields(fish, common, scientific);
}

void output_entity_detail(const cJSON *entry, const char *noun)
{
    if (entry == NULL) return;

    /* When the include-images flag is set for non-JSON mode, display the
     * base64 thumbnail on top of the fish data. This can be passed to any
     * type of supplied or customer helper script to decode the image data
     * and display it with a terminal-based image rendering program. */
    print_image_block("thumbnail",
                      cJSON_GetObjectItemCaseSensitive(entry, "thumbnail"));

    const cJSON *name = cJSON_GetObjectItem(entry, "name");
    if (cJSON_IsString(name)) {
        printty("%s", STYLE.heading, name->valuestring);
        printty("  (%s)\n", STYLE.dim, noun);
    }

    print_detail_fields(entry, name, NULL);
}

void output_words(const cJSON *words)
{
    if (words == NULL) return;

    const cJSON *field = NULL;
    cJSON_ArrayForEach(field, words)
    {
        /* The longest word sets the column of the meanings */
        int width = 0;
        const cJSON *entry = NULL;
        cJSON_ArrayForEach(entry, field)
        {
            const cJSON *word = cJSON_GetObjectItemCaseSensitive(entry, "word");
            if (cJSON_IsString(word) &&
                (int)strlen(word->valuestring) > width) {
                width = (int)strlen(word->valuestring);
            }
        }

        printty("%s\n", STYLE.heading, field->string);

        /* A list without meanings (hook sizes) is one line */
        const cJSON *first =
            cJSON_GetObjectItemCaseSensitive(field->child, "meaning");
        if (first == NULL) {
            printty("  ", (sanitty_opts_t){0});
            bool first_word = true;

            cJSON_ArrayForEach(entry, field)
            {
                const cJSON *word =
                    cJSON_GetObjectItemCaseSensitive(entry, "word");
                printty("%s%s", STYLE.value, first_word ? "" : ", ",
                        word->valuestring);
                first_word = false;
            }

            printty("\n\n", (sanitty_opts_t){0});
            continue;
        }

        cJSON_ArrayForEach(entry, field)
        {
            const cJSON *word = cJSON_GetObjectItemCaseSensitive(entry, "word");
            const cJSON *meaning =
                cJSON_GetObjectItemCaseSensitive(entry, "meaning");
            printty("  %-*s  ", STYLE.label, width, word->valuestring);
            printty("%s\n", STYLE.value,
                    cJSON_IsString(meaning) ? meaning->valuestring : "");
        }

        printty("\n", (sanitty_opts_t){0});
    }
}

void output_metadata(const cJSON *metadata)
{
    if (metadata == NULL) return;
    print_object(metadata);
}

void output_fish_list(const cJSON *fish, const char *columns_csv)
{
    const cJSON *first = cJSON_GetArrayItem(fish, 0);
    if (first == NULL) return;

    char columns_copy[512];
    const char *columns[64];
    int column_count = 0;

    /* Display the field column headers.
     * Depending on what the user specifies as option flags, display either
     * all the columns in the database, or just the default columns (id,
     * common name, and scientific name) */
    if (columns_csv != NULL) {
        snprintf(columns_copy, sizeof(columns_copy), "%s", columns_csv);
        for (char *name = strtok(columns_copy, ","); name != NULL;
             name = strtok(NULL, ",")) {
            if (column_count < 64) columns[column_count++] = name;
        }
    } else {
        columns[column_count++] = "id";
        columns[column_count++] = "common_name";
        columns[column_count++] = "scientific_name";
    }

    int widths[64]; /* grows dynamically */
    char text[1024];

    for (int c = 0; c < column_count; c++) {
        widths[c] = (int)strlen(columns[c]);

        const cJSON *row = NULL;
        cJSON_ArrayForEach(row, fish)
        {
            cell_to_text(row, columns[c], text, sizeof(text));
            fit_cell(text, CELL_MAX);
            int len = (int)strlen(text);
            if (len > widths[c]) widths[c] = len;
        }
    }

    /* Print all columns padded to fixed width */
    char column_text[128];
    for (int c = 0; c < column_count; c++) {
        bool last = (c == column_count - 1);
        key_to_label(columns[c], column_text, sizeof(column_text));
        printty("%-*s%s",
                (sanitty_opts_t){
                    .fg_color_256 = LIBREFISH_PALETTE_DEFAULT_TEAL_256,
                    .fg_color = LIBREFISH_PALETTE_DEFAULT_TEAL,
                    .color_scope = SANITTY_SCOPE_FULL,
                    .style = SANITTY_STYLE_BOLD | SANITTY_STYLE_UNDERLINE},
                last ? 0 : widths[c], column_text, last ? "\n" : "  ");
    }

    /* Print one row per fish entry padded to fixed width */
    const cJSON *row = NULL;

    cJSON_ArrayForEach(row, fish)
    {
        for (int c = 0; c < column_count; c++) {
            bool last = (c == column_count - 1);
            cell_to_text(row, columns[c], text, sizeof(text));
            fit_cell(text, CELL_MAX);
            printty("%-*s%s", STYLE.value, last ? 0 : widths[c], text,
                    last ? "\n" : "  ");
        }
    }
}

void output_set_units(output_unit_t units)
{
    if (units < OUTPUT_UNITS_METRIC || units > OUTPUT_UNITS_BOTH) return;
    units_mode = units;
}

void output_set_json_mode(bool on)
{
    json_mode = on;
}

bool output_json_mode(void)
{
    return json_mode;
}

void output_set_include_null(bool on)
{
    include_null = on;
}

bool output_include_null(void)
{
    return include_null;
}
