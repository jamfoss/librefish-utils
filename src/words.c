/**
 * @file words.c
 * @brief The word lists of the fixed-word fields and their meanings. See
 *        words.h. Keep each list in the same order as the CHECK rule of
 *        its column in db.c.
 */

#include <stdio.h>
#include <string.h>
#include <ctype.h>

#include "words.h"
#include "error.h"

/**
 * @brief One row of the hook size scale. Hook sizes have no meanings to
 *        give: one size is one word.
 */
#define HOOK_SIZE(size) {"hook_size", size, NULL}

/**
 * @brief Every allowed word of every word-list field, grouped by field, in
 *        the same order as the CHECK rule of its column in db.c (the order
 *        the help prints them in). tests/smoke/check_words.py compares the
 *        two.
 */
static const librefish_word_t WORDS[] = {
    /* ---- fish ---- */
    {"habitat_type", "reef", "coral or rocky reefs"},
    {"habitat_type", "kelp_forest",
     "underwater forests of large brown seaweed"},
    {"habitat_type", "riverine", "rivers and streams"},
    {"habitat_type", "estuary", "where a river meets the sea"},
    {"habitat_type", "open_ocean", "open water far from the coast"},
    {"habitat_type", "lake", "lakes and reservoirs"},
    {"habitat_type", "pond", "small, shallow still water"},
    {"habitat_type", "wetland", "marshes, swamps and bogs"},
    {"habitat_type", "mangrove",
     "coastal forests of salt-tolerant trees standing in the water"},

    {"water_type", "marine", "salt water: seas and oceans"},
    {"water_type", "freshwater", "rivers, streams, lakes and ponds"},
    {"water_type", "brackish",
     "a mix of salt and fresh water, such as an estuary"},

    {"migration", "anadromous",
     "lives in the sea, swims up rivers to spawn (salmon, striped bass)"},
    {"migration", "catadromous",
     "lives in fresh water, swims to the sea to spawn (American eel)"},
    {"migration", "amphidromous",
     "moves between fresh and salt water, but not to spawn"},
    {"migration", "potamodromous", "migrates within fresh water only"},
    {"migration", "oceanodromous",
     "migrates within the sea only (tuna, bluefish)"},
    {"migration", "non_migratory", "stays in one area all its life"},

    {"activity", "diurnal", "active by day"},
    {"activity", "nocturnal", "active by night"},
    {"activity", "crepuscular", "active at dawn and dusk"},
    {"activity", "cathemeral", "active at any time, no clear pattern"},
    {"activity", "matutinal", "active at dawn only"},
    {"activity", "vespertine", "active at dusk only"},

    {"social_structure", "solitary", "lives alone"},
    {"social_structure", "shoaling", "stays in loose groups"},
    {"social_structure", "schooling",
     "swims in tight groups that move together"},
    {"social_structure", "family_groups",
     "lives in pairs or small family groups"},

    {"hunting_strategy", "ambush",
     "waits hidden, then strikes prey that comes close"},
    {"hunting_strategy", "pursuit", "chases prey down in open water"},
    {"hunting_strategy", "stalking", "follows prey slowly before striking"},
    {"hunting_strategy", "grazing",
     "picks at plants, algae or small animals on surfaces"},
    {"hunting_strategy", "filter_feeding", "strains plankton out of the water"},
    {"hunting_strategy", "foraging",
     "searches the bottom for food by smell and taste"},

    {"feeding_zone", "benthic", "on the bottom itself"},
    {"feeding_zone", "demersal", "near the bottom"},
    {"feeding_zone", "benthopelagic", "near the bottom and in mid-water"},
    {"feeding_zone", "pelagic", "in open water, well off the bottom"},
    {"feeding_zone", "surface", "at the surface"},

    {"diet", "piscivore", "eats mostly other fish"},
    {"diet", "invertivore",
     "eats invertebrates: crayfish, crabs, shrimp, worms"},
    {"diet", "insectivore", "eats mostly insects"},
    {"diet", "planktivore", "eats plankton"},
    {"diet", "herbivore", "eats plants and algae"},
    {"diet", "detritivore", "eats dead plant and animal matter"},
    {"diet", "omnivore", "eats both plants and animals"},

    {"danger", "harmless", "no danger when handled normally"},
    {"danger", "injury", "can cut or stab with teeth, spines or gill covers"},
    {"danger", "venomous", "has venomous spines or a venomous bite"},
    {"danger", "electric", "can give an electric shock"},

    {"edibility_status", "edible", "good to eat"},
    {"edibility_status", "edible_with_caution",
     "safe with care: eating limits, careful cleaning"},
    {"edibility_status", "not_recommended",
     "edible but poor tasting or often unsafe"},
    {"edibility_status", "inedible", "not to be eaten"},

    {"population_level", "LC", "Least Concern (IUCN Red List)"},
    {"population_level", "NT", "Near Threatened"},
    {"population_level", "VU", "Vulnerable"},
    {"population_level", "EN", "Endangered"},
    {"population_level", "CR", "Critically Endangered"},
    {"population_level", "EW", "Extinct in the Wild"},
    {"population_level", "EX", "Extinct"},
    {"population_level", "DD", "Data Deficient: not enough data to judge"},
    {"population_level", "NE", "Not Evaluated"},

    /* ---- baits ---- */
    {"bait_type", "live", "alive on the hook: minnows, worms, crickets"},
    {"bait_type", "dead", "whole and dead: shiners, shrimp"},
    {"bait_type", "cut", "pieces of fish or squid"},
    {"bait_type", "prepared",
     "made or mixed: dough bait, cheese, scented pellets"},
    {"bait_type", "plant", "corn, bread, fruit"},

    /* ---- lures ---- */
    {"lure_type", "crankbait",
     "hard body with a lip that makes it dive when reeled"},
    {"lure_type", "jerkbait",
     "long hard minnow shape worked with sharp twitches"},
    {"lure_type", "spinnerbait",
     "bent wire with spinning blades above a skirted hook"},
    {"lure_type", "buzzbait",
     "like a spinnerbait, with a propeller that churns the surface"},
    {"lure_type", "spinner", "a blade spinning around a straight wire"},
    {"lure_type", "spoon", "curved metal that wobbles"},
    {"lure_type", "jig",
     "a weighted head on a hook, often with a skirt or trailer"},
    {"lure_type", "soft_plastic",
     "soft worms, grubs and creatures, rigged many ways"},
    {"lure_type", "swimbait", "a realistic fish-shaped body that swims"},
    {"lure_type", "topwater",
     "floats and is worked on the surface: poppers, walkers"},
    {"lure_type", "blade_bait", "a thin metal blade that vibrates"},
    {"lure_type", "fly",
     "feathers and fur tied on a hook, cast with a fly rod"},
    {"lure_type", "other", "anything else"},

    /* ---- rods ---- */
    {"reel_type", "spinning",
     "open reel under the rod; easy to learn, good with light lures"},
    {"reel_type", "baitcasting",
     "spool on top of the rod; accurate, for heavier lures and line"},
    {"reel_type", "spincast", "closed push-button reel; the simplest to use"},
    {"reel_type", "conventional",
     "strong spool on top of the rod, for trolling and big fish"},
    {"reel_type", "fly", "holds fly line, whose weight carries the cast"},
    {"reel_type", "none", "a fixed line with no reel: cane pole, tenkara"},

    {"line_type", "monofilament",
     "one strand of nylon; stretches, cheap, easy to knot"},
    {"line_type", "fluorocarbon",
     "nearly invisible underwater, sinks, resists scrapes"},
    {"line_type", "braid",
     "woven fibers; no stretch, very thin for its strength"},
    {"line_type", "fly_line", "thick coated line whose weight casts the fly"},

    {"leader_type", "monofilament", "absorbs shocks, cheap"},
    {"leader_type", "fluorocarbon",
     "hard to see, resists scrapes from rocks and teeth"},
    {"leader_type", "wire", "steel or titanium; sharp teeth cannot cut it"},

    {"hook_type", "j", "the classic J shape"},
    {"hook_type", "circle",
     "point turned in; hooks the corner of the mouth, good for release"},
    {"hook_type", "octopus", "short shank, eye bent back; for live bait"},
    {"hook_type", "treble", "three points on one shank; used on lures"},
    {"hook_type", "aberdeen",
     "long thin wire; for light bait, bends free from snags"},
    {"hook_type", "worm", "offset shank for rigging soft plastics weedless"},
    {"hook_type", "jig", "bent 90 degrees at the eye, molded into jig heads"},
    {"hook_type", "other", "anything else"},

    /* Smallest to largest. Sizes are words, not numbers: "1/0" is bigger
     * than "1", and "6" is smaller than "2" */
    HOOK_SIZE("32"),
    HOOK_SIZE("30"),
    HOOK_SIZE("28"),
    HOOK_SIZE("26"),
    HOOK_SIZE("24"),
    HOOK_SIZE("22"),
    HOOK_SIZE("20"),
    HOOK_SIZE("18"),
    HOOK_SIZE("16"),
    HOOK_SIZE("14"),
    HOOK_SIZE("12"),
    HOOK_SIZE("10"),
    HOOK_SIZE("8"),
    HOOK_SIZE("6"),
    HOOK_SIZE("4"),
    HOOK_SIZE("2"),
    HOOK_SIZE("1"),
    HOOK_SIZE("1/0"),
    HOOK_SIZE("2/0"),
    HOOK_SIZE("3/0"),
    HOOK_SIZE("4/0"),
    HOOK_SIZE("5/0"),
    HOOK_SIZE("6/0"),
    HOOK_SIZE("7/0"),
    HOOK_SIZE("8/0"),
    HOOK_SIZE("9/0"),
    HOOK_SIZE("10/0"),
    HOOK_SIZE("11/0"),
    HOOK_SIZE("12/0"),
    HOOK_SIZE("13/0"),
    HOOK_SIZE("14/0"),
    HOOK_SIZE("15/0"),
    HOOK_SIZE("16/0"),
    HOOK_SIZE("17/0"),
    HOOK_SIZE("18/0"),
    HOOK_SIZE("19/0"),
    HOOK_SIZE("20/0"),
};

/** @brief The number of rows in WORDS. */
#define WORD_COUNT (sizeof(WORDS) / sizeof(WORDS[0]))

/**
 * @brief The name of the word list a field uses: hook_size_min and
 *        hook_size_max share the "hook_size" list; every other field has a
 *        list of its own name.
 * @param field A field name.
 * @return The list's name (a static string or @p field itself).
 * @par Callers
 *      words.c: librefish_words_check(),
 *      words.c: librefish_words_field_has_list(),
 *      words.c: librefish_words_to_json()
 */
static const char *list_name(const char *field)
{
    if (strcmp(field, "hook_size_min") == 0 ||
        strcmp(field, "hook_size_max") == 0) {
        return "hook_size";
    }

    return field;
}

bool librefish_words_field_has_list(const char *field)
{
    const char *name = list_name(field);
    for (size_t i = 0; i < WORD_COUNT; i++) {
        if (strcmp(WORDS[i].field, name) == 0) return true;
    }

    return false;
}

/**
 * @brief The free-text list fields stored lowercase, with no spaces at the
 *        ends, so a search matches every entry (the same rule as their CHECK
 *        constraints in db.c).
 */
static const char *const LOWERCASE_FIELDS[] = {
    "structure",
    "catching_techniques",
    "other_gear",
    "technique",
};

/**
 * @brief Checks a value of one of the LOWERCASE_FIELDS: not empty, no
 *        uppercase letters, no space at the start or end. Reports an
 *        INVALID_VALUE error with a hint when it breaks the rule.
 * @param field The field the value is for; other fields always pass.
 * @param value The value.
 * @return true when @p field is not listed or the value follows the rule.
 * @par Callers
 *      words.c: librefish_words_check()
 */
static bool check_lowercase(const char *field, const char *value)
{
    bool listed = false;
    for (size_t i = 0;
         i < sizeof(LOWERCASE_FIELDS) / sizeof(LOWERCASE_FIELDS[0]); i++) {
        if (strcmp(field, LOWERCASE_FIELDS[i]) == 0) listed = true;
    }

    if (!listed) return true;

    size_t length = strlen(value);
    bool ok = length > 0 && !isspace((unsigned char)value[0]) &&
              !isspace((unsigned char)value[length - 1]);
    for (size_t i = 0; ok && i < length; i++) {
        if (isupper((unsigned char)value[i])) ok = false;
    }

    if (!ok) {
        librefish_error(
            LIBREFISH_ERROR_INVALID_VALUE,
            "'%s' in %s must be lowercase, with no spaces at the start or end",
            value, field);
        librefish_error_hint(
            "%s is stored lowercase so that searches match every entry", field);
    }

    return ok;
}

bool librefish_words_check(const char *field, const char *value)
{
    if (!check_lowercase(field, value)) return false;

    const char *name = list_name(field);
    bool has_list = false;

    for (size_t i = 0; i < WORD_COUNT; i++) {
        if (strcmp(WORDS[i].field, name) != 0) continue;
        has_list = true;
        if (strcmp(WORDS[i].word, value) == 0) return true;
    }

    if (!has_list) return true;

    /* Lists the words, joined by ", ", as far as they fit in the hint */
    char words[400] = "";
    size_t used = 0;
    for (size_t i = 0; i < WORD_COUNT; i++) {
        if (strcmp(WORDS[i].field, name) != 0) continue;

        int n = snprintf(words + used, sizeof(words) - used, "%s%s",
                         used > 0 ? ", " : "", WORDS[i].word);
        if (n < 0 || (size_t)n >= sizeof(words) - used) break;
        used += (size_t)n;
    }

    librefish_error(LIBREFISH_ERROR_INVALID_VALUE, "'%s' is not a valid %s",
                    value, field);
    librefish_error_hint(
        "use one of: %s ('librefish --help-more %s' shows what each one means)",
        words, name);
    return false;
}

cJSON *librefish_words_to_json(const char *field)
{
    const char *name = field != NULL ? list_name(field) : NULL;
    if (name != NULL && !librefish_words_field_has_list(name)) return NULL;

    cJSON *root = cJSON_CreateObject();
    if (root == NULL) return NULL;

    for (size_t i = 0; i < WORD_COUNT; i++) {
        if (name != NULL && strcmp(WORDS[i].field, name) != 0) continue;

        /* One array per field, made when its first word is seen */
        cJSON *list = cJSON_GetObjectItemCaseSensitive(root, WORDS[i].field);
        if (list == NULL) list = cJSON_AddArrayToObject(root, WORDS[i].field);
        if (list == NULL) break;

        cJSON *entry = cJSON_CreateObject();
        if (entry == NULL) break;

        cJSON_AddStringToObject(entry, "word", WORDS[i].word);
        if (WORDS[i].meaning != NULL) {
            cJSON_AddStringToObject(entry, "meaning", WORDS[i].meaning);
        }

        cJSON_AddItemToArray(list, entry);
    }

    return root;
}
