/**
 * @file metrimp.c
 * @brief The unit table and the three public functions of metrimp.
 *
 * Everything metrimp knows about units lives in one constant table,
 * UNITS, indexed directly by metrimp_unit_t. The functions only
 * range-check the unit they are given and then read its row, so there is
 * no searching, no allocation and no state.
 *
 * @par Adding a unit
 * 1. Add its name to metrimp_unit_t in metrimp.h, inside its kind's
 *    group and before METRIMP_UNIT_COUNT (with a doc comment).
 * 2. Add one row to UNITS below: `[METRIMP_UNIT_X] = {symbol, factor,
 *    offset, kind}`, where the factor is how many base units (kg, m, m/s
 *    or K) one of the new unit is, and the offset is 0.0 unless the
 *    unit's zero differs from the base unit's zero (only Celsius and
 *    Fahrenheit so far). Write all four values: a row with three would
 *    put the kind in the offset slot and leave the kind as NONE. Prefer
 *    an exact definition, and write it as an expression when that is
 *    clearer (e.g. `1852.0 / 3600.0`).
 * Nothing else changes: the table size and the range check both follow
 * METRIMP_UNIT_COUNT automatically.
 */

#include <stddef.h>
#include "metrimp.h"

/*
 * =================================================================== Units
 */

/**
 * @brief Everything the library knows about one unit: one row of UNITS.
 */
typedef struct {
    /** Short display symbol, e.g. "kg"; UTF-8 (ASCII except the two
     * degree signs). */
    const char *symbol;
    /** How many base units (kg, m, m/s or K) one of this unit is. */
    double factor;
    /** Added after multiplying by factor to reach the base unit. 0.0 for
     * every unit except Celsius and Fahrenheit, whose zero is not the
     * base unit's zero. */
    double offset;
    /** Which quantity it measures; conversion needs equal kinds. */
    metrimp_kind_t kind;
} unit_info_t;

/**
 * @brief The unit table, indexed directly by metrimp_unit_t.
 *
 * Each row sits at the position equal to its unit's enum value, placed
 * there by a C99 designated array initializer (`[METRIMP_UNIT_POUND] =
 * ...`), so looking up a unit is a single array access: `UNITS[unit]`.
 * The order the rows are written in does not matter.
 *
 * The table is sized by METRIMP_UNIT_COUNT, so it always has exactly one
 * row per enum value. The METRIMP_UNIT_NONE row is not written, and the
 * C standard fills unwritten rows with zeros: symbol NULL, factor 0,
 * offset 0, kind METRIMP_KIND_NONE. It is never read anyway, because
 * every public function rejects METRIMP_UNIT_NONE first.
 *
 * @warning Indexing with a value outside 0..METRIMP_UNIT_COUNT-1 reads
 *          memory past the end of the array (undefined behavior: garbage
 *          or a crash, often with no error at all). Every access must be
 *          guarded by unit_is_valid().
 *
 * Factors are exact legal definitions (NIST SP 811, Appendix B):
 * 1 lb = 0.45359237 kg, 1 oz = 1/16 lb, 1 in = 0.0254 m, 1 ft = 12 in,
 * 1 yd = 3 ft, 1 mi = 5280 ft, 1 fathom = 6 ft, 1 nmi = 1852 m,
 * 1 mph = 1 mi per hour = 0.44704 m/s, 1 knot = 1 nmi per hour, and
 * 1 km/h = 1000 m / 3600 s = 1/3.6 m/s. The divisions are calculated by
 * the compiler, since they are made only of constants.
 */
static const unit_info_t UNITS[METRIMP_UNIT_COUNT] = {
    /* Mass: factors are in kilograms */
    [METRIMP_UNIT_GRAM] = {"g", 0.001, 0.0, METRIMP_KIND_MASS},
    [METRIMP_UNIT_KILOGRAM] = {"kg", 1.0, 0.0, METRIMP_KIND_MASS},
    [METRIMP_UNIT_OUNCE] = {"oz", 0.028349523125, 0.0, METRIMP_KIND_MASS},
    [METRIMP_UNIT_POUND] = {"lb", 0.45359237, 0.0, METRIMP_KIND_MASS},
    /* Length: factors are in meters */
    [METRIMP_UNIT_MILLIMETER] = {"mm", 0.001, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_CENTIMETER] = {"cm", 0.01, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_METER] = {"m", 1.0, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_KILOMETER] = {"km", 1000.0, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_INCH] = {"in", 0.0254, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_FOOT] = {"ft", 0.3048, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_YARD] = {"yd", 0.9144, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_MILE] = {"mi", 1609.344, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_NAUTICAL_MILE] = {"nmi", 1852.0, 0.0, METRIMP_KIND_LENGTH},
    [METRIMP_UNIT_FATHOM] = {"ftm", 1.8288, 0.0, METRIMP_KIND_LENGTH},
    /* Speed: factors are in meters per second */
    [METRIMP_UNIT_METERS_PER_SECOND] = {"m/s", 1.0, 0.0, METRIMP_KIND_SPEED},
    [METRIMP_UNIT_KILOMETERS_PER_HOUR] = {"km/h", 1.0 / 3.6,
                                          0.0, METRIMP_KIND_SPEED},
    [METRIMP_UNIT_MILES_PER_HOUR] = {"mph", 0.44704, 0.0, METRIMP_KIND_SPEED},
    [METRIMP_UNIT_KNOT] = {"kn", 1852.0 / 3600.0, 0.0, METRIMP_KIND_SPEED},
    /* Temperature: factors and offsets are in kelvin.
     *      kelvin = celsius + 273.15
     *      kelvin = (fahrenheit + 459.67) * 5/9
     *             = fahrenheit * 5/9 + 459.67 * 5/9
     * The degree sign is written as its two UTF-8 bytes, C2 B0, so every
     * compiler stores the same bytes, whatever character set it assumes
     * the source file uses. "\xC2\xB0" must be its own string piece:
     * in "\xC2\xB0C" the C would be read as a third hex digit. */
    [METRIMP_UNIT_KELVIN] = {"K", 1.0, 0.0, METRIMP_KIND_TEMPERATURE},
    [METRIMP_UNIT_CELSIUS] = {"\xC2\xB0" "C", 1.0, 273.15, METRIMP_KIND_TEMPERATURE},
    [METRIMP_UNIT_FAHRENHEIT] = {"\xC2\xB0" "F", 5.0 / 9.0, 459.67 * 5.0 / 9.0, METRIMP_KIND_TEMPERATURE},
};

/**
 * @brief Check that a unit is a real unit, i.e. a safe index into UNITS.
 *
 * An enum variable can hold any integer (e.g. a caller's bad cast such as
 * `(metrimp_unit_t)99`), so this must be checked before every table
 * access. Valid units lie strictly between METRIMP_UNIT_NONE and
 * METRIMP_UNIT_COUNT; both of those are rejected, as is anything negative
 * or larger. This is the only place the rule is written, so a change to
 * it happens once.
 *
 * @param unit The unit to check.
 * @return true if `unit` names a row of UNITS, false otherwise.
 * @par Callers
 *      metrimp.c: metrimp_convert(), metrimp_symbol(), metrimp_kind()
 */
static bool unit_is_valid(metrimp_unit_t unit)
{
    if (unit <= METRIMP_UNIT_NONE || unit >= METRIMP_UNIT_COUNT) {
        return false;
    }

    return true;
}

/*
 * ============================================================== Converting
 */

/*
 * The checks run in a fixed order: the output pointer first (writing
 * through NULL would crash), then both units (so UNITS is only indexed
 * with valid values), then their kinds (so kg -> mph is refused instead
 * of returning a meaningless number). Only after all three pass is *out
 * written, so a failed call never changes the caller's variable.
 */
bool metrimp_convert(double value, metrimp_unit_t from, metrimp_unit_t to,
                     double *out)
{
    if (out == NULL) return false;

    if (!unit_is_valid(from) || !unit_is_valid(to)) return false;
    if (UNITS[from].kind != UNITS[to].kind) return false;

    /* Up to the base unit, then down to the target unit:
     *   base   = value * factor(from) + offset(from)
     *   result = (base - offset(to)) / factor(to)
     * Every offset except a temperature's is 0, so for mass, length and
     * speed this is exactly value * factor(from) / factor(to). */
    double base = value * UNITS[from].factor + UNITS[from].offset;
    *out = (base - UNITS[to].offset) / UNITS[to].factor;
    return true;
}

/* Returns the row's string literal, which lives for the whole program. */
const char *metrimp_symbol(metrimp_unit_t unit)
{
    if (!unit_is_valid(unit)) return NULL;
    return UNITS[unit].symbol;
}

/* METRIMP_KIND_NONE doubles as the "invalid unit" answer. */
metrimp_kind_t metrimp_kind(metrimp_unit_t unit)
{
    if (!unit_is_valid(unit)) return METRIMP_KIND_NONE;
    return UNITS[unit].kind;
}
