/**
 * @file metrimp.h
 * @brief Small, portable metric <-> imperial unit conversion for C.
 *
 * metrimp converts a number from one unit of measurement to another unit
 * of the same kind: mass (g, kg, oz, lb), length (mm, cm, m, km, in, ft,
 * yd, mi, nmi, ftm), speed (m/s, km/h, mph, kn) and temperature (°C, °F,
 * K). It has no dependencies beyond the C99 standard library, allocates
 * no memory, keeps no state and prints nothing, so it can be dropped into
 * any project and called from anywhere.
 *
 * @par How conversion works
 * Every kind of unit has one base unit: the kilogram for mass, the meter
 * for length, the meter per second for speed and the kelvin for
 * temperature. Each unit is stored with two numbers: its factor, how many
 * base units one of that unit is (one pound is 0.45359237 kg, so the
 * pound's factor is 0.45359237), and its offset, which is 0 for every
 * unit except Celsius and Fahrenheit (their zero is not 0 K). Converting
 * goes up to the base unit and back down to the target:
 *
 *     base   = value * factor(from) + offset(from)
 *     result = (base - offset(to)) / factor(to)
 *
 * so 5 lb -> kg is 5 * 0.45359237 / 1.0 = 2.26796185 kg, and
 * 20 °C -> °F is (20 + 273.15 - 255.372...) / (5/9) = 68 °F. Because
 * every unit is related to one base unit, N units need only N rows
 * instead of a separate formula for every pair of units.
 *
 * @par Accuracy
 * Every imperial factor is an exact legal definition, not a rounded
 * measurement: the international yard and pound (1959) define
 * 1 yd = 0.9144 m and 1 lb = 0.45359237 kg exactly, and the international
 * nautical mile is exactly 1852 m. See NIST Special Publication 811,
 * Appendix B. Results are computed in double precision (about 15-16
 * significant digits), so the only error is the last-digit rounding that
 * every floating-point calculation has. Round results for display
 * yourself, e.g. printf("%.1f").
 *
 * @par Usage
 * @code
 * #include "metrimp.h"
 *
 * double lb;
 * if (metrimp_convert(2.5, METRIMP_UNIT_KILOGRAM, METRIMP_UNIT_POUND, &lb)) {
 *     printf("2.5 kg = %.1f %s\n", lb, metrimp_symbol(METRIMP_UNIT_POUND));
 * } else {
 *     // invalid unit, or units of different kinds (e.g. kg -> mph)
 * }
 * @endcode
 * prints `2.5 kg = 5.5 lb`.
 *
 * @par Temperatures are points, not differences
 * Temperature conversion treats values as readings on a thermometer:
 * 10 °C -> 50 °F. A temperature *difference* converts without the offset
 * (a rise of 10 °C is a rise of 18 °F), which metrimp_convert() does not
 * do; multiply by 1.8 yourself for differences.
 *
 * @par Symbols are UTF-8
 * Every symbol is plain ASCII except "°C" and "°F", whose degree sign is
 * the two-byte UTF-8 character U+00B0. A terminal or file that is not
 * UTF-8 may show it as garbage. To print symbols safely on any terminal,
 * use a library that checks the terminal first, such as sanitty (which
 * replaces non-ASCII characters when the terminal cannot show them), or
 * check the locale yourself before printing.
 *
 * @par Not supported (yet)
 * Parsing text such as "5 lb" is not provided.
 *
 * @par Thread safety
 * Every function only reads a constant table, so all of them are safe to
 * call from any number of threads at once.
 */

#ifndef METRIMP_H
#define METRIMP_H

/*
 * ================================================================= Version
 */

/**
 * @name Version
 * Semantic Versioning (MAJOR.MINOR.PATCH): MAJOR = breaking changes,
 * MINOR = new features (e.g. new units), PATCH = bug fixes. To release,
 * change only the three numbers below; the combined form is computed
 * from them.
 * @{
 */
#define METRIMP_VERSION_MAJOR 0 /**< breaking changes */
#define METRIMP_VERSION_MINOR 2 /**< new features, e.g. new units */
#define METRIMP_VERSION_PATCH 0 /**< bug fixes */

/**
 * @brief The version as one comparable number: 1.2.3 -> 10203.
 *
 * Usable in preprocessor checks, e.g. `#if METRIMP_VERSION >= 100`
 * (0.1.0 or newer). Assumes MINOR and PATCH stay below 100.
 */
#define METRIMP_VERSION                                            \
    (METRIMP_VERSION_MAJOR * 10000 + METRIMP_VERSION_MINOR * 100 + \
     METRIMP_VERSION_PATCH)
/** @} */

/**
 * @brief Turns a macro's value into a string literal (internal helper).
 *
 * Two levels are required: `#` stringifies its argument before it is
 * expanded, so the outer macro forces expansion (MAJOR -> 0) first and
 * the inner macro then stringifies the value ("0"), not the name.
 */
#define METRIMP_STRINGIFY_(x) #x
#define METRIMP_STRINGIFY(x)  METRIMP_STRINGIFY_(x) /**< the outer level */

/** @brief The version as a string literal, e.g. "0.9.0". */
#define METRIMP_VERSION_STRING                                          \
    METRIMP_STRINGIFY(METRIMP_VERSION_MAJOR)                            \
    "." METRIMP_STRINGIFY(METRIMP_VERSION_MINOR) "." METRIMP_STRINGIFY( \
        METRIMP_VERSION_PATCH)

#include <stdbool.h>

/*
 * =================================================================== Units
 */

/**
 * @brief Every unit metrimp can convert.
 *
 * Units are grouped by kind (mass, length, speed, temperature), and their
 * order has no other meaning: always refer to a unit by its name, never by
 * its number, because new units may be inserted in later versions.
 *
 * Mass and length units are spelled out in full; speed units are spelled
 * out too (e.g. METRIMP_UNIT_KILOMETERS_PER_HOUR), so every name follows
 * the same rule. The short symbol for display, e.g. "km/h", comes from
 * metrimp_symbol().
 *
 * METRIMP_UNIT_NONE (0) is deliberately not a unit, so a variable or
 * struct field that was never set is rejected instead of silently
 * meaning grams. METRIMP_UNIT_COUNT is also not a unit (see below).
 */
typedef enum {
    /** Not a unit: the "unset" value; always rejected. */
    METRIMP_UNIT_NONE = 0,

    /* Mass (base unit: kilogram) */
    /** Gram, "g": 0.001 kg. */
    METRIMP_UNIT_GRAM,
    /** Kilogram, "kg": the base unit of mass. */
    METRIMP_UNIT_KILOGRAM,
    /** Avoirdupois ounce, "oz": 1/16 lb, exactly 0.028349523125 kg. */
    METRIMP_UNIT_OUNCE,
    /** Avoirdupois pound, "lb": exactly 0.45359237 kg. */
    METRIMP_UNIT_POUND,

    /* Length (base unit: meter) */
    /** Millimeter, "mm": 0.001 m. */
    METRIMP_UNIT_MILLIMETER,
    /** Centimeter, "cm": 0.01 m. */
    METRIMP_UNIT_CENTIMETER,
    /** Meter, "m": the base unit of length. */
    METRIMP_UNIT_METER,
    /** Kilometer, "km": 1000 m. */
    METRIMP_UNIT_KILOMETER,
    /** Inch, "in": exactly 0.0254 m. */
    METRIMP_UNIT_INCH,
    /** Foot, "ft": 12 in, exactly 0.3048 m. */
    METRIMP_UNIT_FOOT,
    /** Yard, "yd": 3 ft, exactly 0.9144 m. */
    METRIMP_UNIT_YARD,
    /** Statute mile, "mi": 5280 ft, exactly 1609.344 m. */
    METRIMP_UNIT_MILE,
    /** International nautical mile, "nmi": exactly 1852 m. */
    METRIMP_UNIT_NAUTICAL_MILE,
    /** Fathom, "ftm": 6 ft, exactly 1.8288 m (water depth). */
    METRIMP_UNIT_FATHOM,

    /* Speed (base unit: meter per second) */
    /** Meters per second, "m/s": the base unit of speed. */
    METRIMP_UNIT_METERS_PER_SECOND,
    /** Kilometers per hour, "km/h": 1/3.6 m/s. */
    METRIMP_UNIT_KILOMETERS_PER_HOUR,
    /** Miles per hour, "mph": exactly 0.44704 m/s. */
    METRIMP_UNIT_MILES_PER_HOUR,
    /** Knot, "kn": one nautical mile per hour, 1852/3600 m/s. */
    METRIMP_UNIT_KNOT,

    /* Temperature (base unit: kelvin) */
    /** Kelvin, "K": the base unit of temperature; 0 K is absolute zero. */
    METRIMP_UNIT_KELVIN,
    /** Degree Celsius, "°C": K - 273.15. */
    METRIMP_UNIT_CELSIUS,
    /** Degree Fahrenheit, "°F": °C * 1.8 + 32. */
    METRIMP_UNIT_FAHRENHEIT,

    /**
     * Not a unit: always equal to the number of values above it,
     * including METRIMP_UNIT_NONE. Used to size the internal table and
     * to range-check units (valid units are greater than
     * METRIMP_UNIT_NONE and less than METRIMP_UNIT_COUNT). Keep it last
     * when adding units, and never pass it to a function.
     */
    METRIMP_UNIT_COUNT /* Sentinel value, used for limiting enum range */
} metrimp_unit_t;

/**
 * @brief The kind of quantity a unit measures.
 *
 * Only units of the same kind can be converted into each other: kilograms
 * to pounds works, kilograms to miles per hour does not.
 */
typedef enum {
    /** Not a kind: returned for an invalid unit. */
    METRIMP_KIND_NONE = 0,
    /** Mass (weight): g, kg, oz, lb. */
    METRIMP_KIND_MASS,
    /** Length (distance, depth): mm, cm, m, km, in, ft, yd, mi, nmi, ftm. */
    METRIMP_KIND_LENGTH,
    /** Speed: m/s, km/h, mph, kn. */
    METRIMP_KIND_SPEED,
    /** Temperature: K, °C, °F. */
    METRIMP_KIND_TEMPERATURE,
    /** Not a kind: the number of values above, for range checks. */
    METRIMP_KIND_COUNT
} metrimp_kind_t;

/*
 * ============================================================== Converting
 */

/**
 * @brief Convert a value from one unit to another unit of the same kind.
 *
 * Computes `(value * factor(from) + offset(from) - offset(to)) /
 * factor(to)` (see "How conversion works") and stores the result in
 * `*out`. Nothing is rounded: round the result yourself for display.
 *
 * The value itself is not checked, so zero, negative numbers, infinity
 * and NaN pass through unchanged in meaning (e.g. -5 lb -> -2.27 kg).
 * Whether a value makes sense for its quantity (a negative weight, for
 * instance) is for the caller to decide.
 *
 * @param value The number to convert, in the unit `from`.
 * @param from  The unit `value` is in.
 * @param to    The unit to convert into. It may equal `from`; the value
 *              then comes back unchanged apart from possible last-digit
 *              floating-point rounding.
 * @param out   Where to store the result. Must point to a double owned by
 *              the caller, e.g. `&result`.
 *
 * @return true on success, with the result stored in `*out`.
 * @return false if `out` is NULL, if either unit is METRIMP_UNIT_NONE,
 *         METRIMP_UNIT_COUNT or any other value outside the enum, or if
 *         the two units are of different kinds (e.g. kg -> mph).
 *         `*out` is never written on failure, so it keeps whatever value
 *         it had.
 *
 * @code
 * double mph;
 * if (metrimp_convert(10.0, METRIMP_UNIT_KILOMETERS_PER_HOUR,
 *                     METRIMP_UNIT_MILES_PER_HOUR, &mph)) {
 *     // mph is now about 6.2137
 * }
 * @endcode
 */
bool metrimp_convert(double value, metrimp_unit_t from, metrimp_unit_t to,
                     double *out);

/**
 * @brief Get a unit's short symbol for display, e.g. "kg" or "km/h".
 *
 * Symbols follow common usage: g, kg, oz, lb, mm, cm, m, km, in, ft, yd,
 * mi, nmi, ftm, m/s, km/h, mph, kn, K, °C, °F. All are plain ASCII except
 * °C and °F, which are UTF-8 (see "Symbols are UTF-8" above).
 *
 * @param unit The unit to describe.
 * @return A string literal owned by the library. Do not modify or free
 *         it; it stays valid for the whole run of the program.
 * @return NULL if `unit` is not a valid unit (METRIMP_UNIT_NONE,
 *         METRIMP_UNIT_COUNT or any value outside the enum). Check for
 *         NULL before printing it: passing NULL to printf's %s is
 *         undefined behavior.
 */
const char *metrimp_symbol(metrimp_unit_t unit);

/**
 * @brief Get the kind of quantity a unit measures.
 *
 * Useful for checking in advance whether two units can be converted
 * (they can when their kinds are equal), or for grouping units in a list.
 *
 * @param unit The unit to classify.
 * @return METRIMP_KIND_MASS, METRIMP_KIND_LENGTH, METRIMP_KIND_SPEED or
 *         METRIMP_KIND_TEMPERATURE.
 * @return METRIMP_KIND_NONE if `unit` is not a valid unit.
 */
metrimp_kind_t metrimp_kind(metrimp_unit_t unit);

#endif
