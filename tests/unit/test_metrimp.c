/* test_metrimp.c - checks vendor/metrimp.c: every unit's kind and symbol,
 * every factor and offset, known conversions, temperature points, and
 * that bad input is refused without touching *out.
 * Build and run: tests/unit/run_unit.sh.
 *
 * The expected values below are written out by hand from the unit
 * definitions, never read back from the library, so a table row with a
 * value in the wrong field (e.g. a missing offset that pushes the kind
 * into the offset slot) fails here instead of passing silently. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../vendor/metrimp.h"

static int failures = 0;
#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("FAIL  " __VA_ARGS__);                                      \
            printf("\n");                                                      \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* What each unit must be. factor and offset are relative to the base
 * unit of its kind (kg, m, m/s, K): base = value * factor + offset. */
typedef struct {
    metrimp_unit_t unit;
    const char *symbol;
    metrimp_kind_t kind;
    metrimp_unit_t base;
    double factor;
    double offset;
} expected_t;

static const expected_t EXPECTED[] = {
    {METRIMP_UNIT_GRAM, "g", METRIMP_KIND_MASS, METRIMP_UNIT_KILOGRAM,
     0.001, 0.0},
    {METRIMP_UNIT_KILOGRAM, "kg", METRIMP_KIND_MASS, METRIMP_UNIT_KILOGRAM,
     1.0, 0.0},
    {METRIMP_UNIT_OUNCE, "oz", METRIMP_KIND_MASS, METRIMP_UNIT_KILOGRAM,
     0.028349523125, 0.0},
    {METRIMP_UNIT_POUND, "lb", METRIMP_KIND_MASS, METRIMP_UNIT_KILOGRAM,
     0.45359237, 0.0},
    {METRIMP_UNIT_MILLIMETER, "mm", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     0.001, 0.0},
    {METRIMP_UNIT_CENTIMETER, "cm", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     0.01, 0.0},
    {METRIMP_UNIT_METER, "m", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     1.0, 0.0},
    {METRIMP_UNIT_KILOMETER, "km", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     1000.0, 0.0},
    {METRIMP_UNIT_INCH, "in", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     0.0254, 0.0},
    {METRIMP_UNIT_FOOT, "ft", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     0.3048, 0.0},
    {METRIMP_UNIT_YARD, "yd", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     0.9144, 0.0},
    {METRIMP_UNIT_MILE, "mi", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     1609.344, 0.0},
    {METRIMP_UNIT_NAUTICAL_MILE, "nmi", METRIMP_KIND_LENGTH,
     METRIMP_UNIT_METER, 1852.0, 0.0},
    {METRIMP_UNIT_FATHOM, "ftm", METRIMP_KIND_LENGTH, METRIMP_UNIT_METER,
     1.8288, 0.0},
    {METRIMP_UNIT_METERS_PER_SECOND, "m/s", METRIMP_KIND_SPEED,
     METRIMP_UNIT_METERS_PER_SECOND, 1.0, 0.0},
    {METRIMP_UNIT_KILOMETERS_PER_HOUR, "km/h", METRIMP_KIND_SPEED,
     METRIMP_UNIT_METERS_PER_SECOND, 1.0 / 3.6, 0.0},
    {METRIMP_UNIT_MILES_PER_HOUR, "mph", METRIMP_KIND_SPEED,
     METRIMP_UNIT_METERS_PER_SECOND, 0.44704, 0.0},
    {METRIMP_UNIT_KNOT, "kn", METRIMP_KIND_SPEED,
     METRIMP_UNIT_METERS_PER_SECOND, 1852.0 / 3600.0, 0.0},
    {METRIMP_UNIT_KELVIN, "K", METRIMP_KIND_TEMPERATURE, METRIMP_UNIT_KELVIN,
     1.0, 0.0},
    {METRIMP_UNIT_CELSIUS, "\xC2\xB0" "C", METRIMP_KIND_TEMPERATURE,
     METRIMP_UNIT_KELVIN, 1.0, 273.15},
    {METRIMP_UNIT_FAHRENHEIT, "\xC2\xB0" "F", METRIMP_KIND_TEMPERATURE,
     METRIMP_UNIT_KELVIN, 5.0 / 9.0, 459.67 * 5.0 / 9.0},
};
#define EXPECTED_COUNT (sizeof(EXPECTED) / sizeof(EXPECTED[0]))

/* true when a and b agree to about 12 significant digits */
static int close_to(double a, double b)
{
    double scale = fabs(b) > 1.0 ? fabs(b) : 1.0;
    return fabs(a - b) <= 1e-12 * scale;
}

static double conv(double value, metrimp_unit_t from, metrimp_unit_t to)
{
    double out = NAN;
    if (!metrimp_convert(value, from, to, &out)) {
        printf("FAIL  convert %g %d -> %d refused\n", value, (int)from,
               (int)to);
        failures++;
    }
    return out;
}

int main(void)
{
    /* every enum value between NONE and COUNT has an expected row */
    CHECK(EXPECTED_COUNT == (size_t)METRIMP_UNIT_COUNT - 1,
          "EXPECTED has %zu rows, enum has %d units", EXPECTED_COUNT,
          (int)METRIMP_UNIT_COUNT - 1);

    for (size_t i = 0; i < EXPECTED_COUNT; i++) {
        const expected_t *e = &EXPECTED[i];
        const char *sym = metrimp_symbol(e->unit);

        /* kind and symbol, named explicitly per unit */
        CHECK(metrimp_kind(e->unit) == e->kind, "%s: kind %d, want %d",
              e->symbol, (int)metrimp_kind(e->unit), (int)e->kind);
        CHECK(sym != NULL && strcmp(sym, e->symbol) == 0,
              "%s: symbol is \"%s\"", e->symbol, sym ? sym : "(null)");

        /* 1 unit in the base unit is its factor plus offset; 0 units is
         * the offset alone. Exact: these are single multiply/add steps. */
        double one = conv(1.0, e->unit, e->base);
        double zero = conv(0.0, e->unit, e->base);
        CHECK(close_to(one, e->factor + e->offset), "%s: 1 -> %.17g base",
              e->symbol, one);
        CHECK(close_to(zero, e->offset), "%s: 0 -> %.17g base", e->symbol,
              zero);

        /* identity and round trip to the base unit. Identity is only
         * close, not exact: F -> F still goes through Kelvin and back,
         * and 5/9 has no exact binary form. */
        CHECK(close_to(conv(12.5, e->unit, e->unit), 12.5), "%s: identity",
              e->symbol);
        double there = conv(12.5, e->unit, e->base);
        CHECK(close_to(conv(there, e->base, e->unit), 12.5),
              "%s: round trip", e->symbol);

        /* every pair: same kind converts, different kind is refused and
         * leaves *out alone */
        for (size_t j = 0; j < EXPECTED_COUNT; j++) {
            const expected_t *f = &EXPECTED[j];
            double out = -123.0;
            int ok = metrimp_convert(1.0, e->unit, f->unit, &out);
            if (e->kind == f->kind) {
                CHECK(ok, "%s -> %s refused", e->symbol, f->symbol);
            } else {
                CHECK(!ok && out == -123.0, "%s -> %s accepted",
                      e->symbol, f->symbol);
            }
        }
    }

    /* known conversions */
    CHECK(close_to(conv(10.0, METRIMP_UNIT_POUND, METRIMP_UNIT_KILOGRAM),
                   4.5359237), "10 lb -> kg");
    CHECK(close_to(conv(1.0, METRIMP_UNIT_FOOT, METRIMP_UNIT_INCH), 12.0),
          "1 ft -> in");
    CHECK(close_to(conv(1.0, METRIMP_UNIT_MILE, METRIMP_UNIT_FOOT), 5280.0),
          "1 mi -> ft");
    CHECK(close_to(conv(1.0, METRIMP_UNIT_FATHOM, METRIMP_UNIT_FOOT), 6.0),
          "1 ftm -> ft");
    CHECK(close_to(conv(16.0, METRIMP_UNIT_OUNCE, METRIMP_UNIT_POUND), 1.0),
          "16 oz -> lb");
    CHECK(close_to(conv(36.0, METRIMP_UNIT_KILOMETERS_PER_HOUR,
                        METRIMP_UNIT_METERS_PER_SECOND), 10.0),
          "36 km/h -> m/s");
    CHECK(close_to(conv(1.0, METRIMP_UNIT_KNOT,
                        METRIMP_UNIT_KILOMETERS_PER_HOUR), 1.852),
          "1 kn -> km/h");

    /* temperatures are points on a scale */
    metrimp_unit_t C = METRIMP_UNIT_CELSIUS;
    metrimp_unit_t F = METRIMP_UNIT_FAHRENHEIT;
    metrimp_unit_t K = METRIMP_UNIT_KELVIN;
    CHECK(close_to(conv(0.0, C, F), 32.0), "0 C -> F");
    CHECK(close_to(conv(100.0, C, F), 212.0), "100 C -> F");
    CHECK(close_to(conv(-40.0, C, F), -40.0), "-40 C -> F");
    CHECK(close_to(conv(20.0, C, F), 68.0), "20 C -> F");
    CHECK(close_to(conv(-2.5, C, F), 27.5), "-2.5 C -> F");
    CHECK(close_to(conv(32.0, F, C), 0.0), "32 F -> C");
    CHECK(close_to(conv(212.0, F, C), 100.0), "212 F -> C");
    CHECK(close_to(conv(0.0, K, C), -273.15), "0 K -> C");
    CHECK(close_to(conv(0.0, K, F), -459.67), "0 K -> F");
    CHECK(close_to(conv(-459.67, F, K), 0.0), "-459.67 F -> K");

    /* bad input: refused, *out untouched, no crash */
    int bad[] = {-1, METRIMP_UNIT_NONE, METRIMP_UNIT_COUNT, 99, 1 << 20};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); i++) {
        metrimp_unit_t u = (metrimp_unit_t)bad[i];
        double out = -123.0;
        CHECK(!metrimp_convert(1.0, u, METRIMP_UNIT_METER, &out) &&
                  out == -123.0, "bad from %d", bad[i]);
        CHECK(!metrimp_convert(1.0, METRIMP_UNIT_METER, u, &out) &&
                  out == -123.0, "bad to %d", bad[i]);
        CHECK(metrimp_symbol(u) == NULL, "bad symbol %d", bad[i]);
        CHECK(metrimp_kind(u) == METRIMP_KIND_NONE, "bad kind %d", bad[i]);
    }
    CHECK(!metrimp_convert(1.0, METRIMP_UNIT_METER, METRIMP_UNIT_FOOT, NULL),
          "NULL out accepted");

    if (failures == 0) {
        printf("ALL PASSED (0 failures)\n");
        return 0;
    }
    printf("%d FAILURES\n", failures);
    return 1;
}
