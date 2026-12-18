/**
 * @file db.c
 * @brief The fish table, the schema, opening and transactions, listing and
 *        searching. See db.h; the shared tables are in db_entity.c, images
 *        in db_images.c and the database check in db_check.c.
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <time.h>

#include "../vendor/sqlite3.h"
#include "../vendor/cJSON.h"
#include "../vendor/b64lite.h"
#include "db.h"
#include "style.h"

static void months_to_array(cJSON *row);

/*
 * ======================================= Files, connections, transactions
 */

bool librefish_db_file_exists(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        printty_debug("invalid input parameter: (const char *)path\n");
        return false;
    }

    FILE *f = fopen(path, "r");

    if (f == NULL) {
        printty_debug(
            "specified file does not exist or cannot be opened for read: %s\n",
            path);
        return false;
    }

    fclose(f);
    return true;
}

long librefish_db_file_size(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        printty_debug("invalid input parameter: (const char *)path\n");
        return -1;
    }

    FILE *f = fopen(path, "rb");

    if (f == NULL) {
        printty_debug(
            "specified file does not exist or cannot be opened for read: %s\n",
            path);
        return -1;
    }

    if (fseek(f, 0, SEEK_END) != 0) {
        printty_debug("failed to seek end of file: %s\n", path);
        fclose(f);
        return -1;
    }

    long size = ftell(f);
    if (size == -1L) {
        printty_debug("failed to tell length of file: %s\n", path);
        fclose(f);
        return -1;
    }

    fclose(f);
    return size;
}

sqlite3 *librefish_db_open(const char *path, bool create, bool read_only)
{
    sqlite3 *db = NULL;

    if (path == NULL || path[0] == '\0') {
        printty_debug("no database file path specified\n");
        return NULL;
    }

    /* Read-only: SQLite itself refuses every write on this connection, so
     * a command that only reads can never change the file, and it works on
     * a file the user may not write (a downloaded release database) */
    int flags = read_only
                    ? SQLITE_OPEN_READONLY
                    : SQLITE_OPEN_READWRITE | (create ? SQLITE_OPEN_CREATE : 0);
    if (sqlite3_open_v2(path, &db, flags, NULL) != SQLITE_OK) {
        printty_debug("failed to open database %s: %s\n", path,
                      sqlite3_errmsg(db));
        sqlite3_close(db);
        return NULL;
    }

    /* When another process (such as our webUI API reading the DB) has a hold
     * or lock, wait up to 5 seconds for it */
    sqlite3_busy_timeout(db, 5000);

    char *errmsg = NULL;
    if (sqlite3_exec(db, "PRAGMA foreign_keys = ON;", NULL, NULL, &errmsg) !=
        SQLITE_OK) {
        printty_debug("failed to enable foreign keys: %s\n", errmsg);
        sqlite3_free(errmsg);
        sqlite3_close(db);
        return NULL;
    }

    return db;
}

void librefish_db_close(sqlite3 *db)
{
    sqlite3_close(db);
}

/* Use SQLite savepoints as transactions, so they nest properly with the
 * rest of the codebase. Our use case is that a whole bundle import can run
 * in one outer transaction while each fish or lure it adds opens its own
 * inner one.
 *
 * Note: SAVEPOINT outside a transaction starts one; RELEASE
 * of the outermost savepoint commits it. ROLLBACK TO undoes everything
 * since the matching SAVEPOINT but leaves it open, so it is released
 * right after. */
bool librefish_db_begin(sqlite3 *db)
{
    if (sqlite3_exec(db, "SAVEPOINT librefish;", NULL, NULL, NULL) !=
        SQLITE_OK) {
        printty_debug("failed to begin SQLite transaction: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    printty_debug("SQLite transaction started\n");
    return true;
}

bool librefish_db_commit(sqlite3 *db)
{
    if (sqlite3_exec(db, "RELEASE librefish;", NULL, NULL, NULL) != SQLITE_OK) {
        printty_debug("failed to commit SQLite transaction: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    printty_debug("SQLite transaction committed\n");
    return true;
}

void librefish_db_rollback(sqlite3 *db)
{
    sqlite3_exec(db, "ROLLBACK TO librefish;", NULL, NULL, NULL);
    sqlite3_exec(db, "RELEASE librefish;", NULL, NULL, NULL);
    printty_debug("SQLite transaction rolled back, state restored\n");
}

/*
 * ========================================== Schema, creating, and version
 */

/* Every hook size, for the CHECK lists of the rods table. Adjacent string
 * literals are joined by the compiler, so this text is pasted into the
 * middle of the CREATE TABLE string below. */
/** @brief Every hook size, pasted into the rods table's CHECK rules. */
#define HOOK_SIZES                                                         \
    "'32', '30', '28', '26', '24', '22', '20', '18', '16', '14', '12', "   \
    "'10', '8', '6', '4', '2', '1', '1/0', '2/0', '3/0', '4/0', '5/0', "   \
    "'6/0', '7/0', '8/0', '9/0', '10/0', '11/0', '12/0', '13/0', '14/0', " \
    "'15/0', '16/0', '17/0', '18/0', '19/0', '20/0'"

/* The name of a shared entry (family, genus, lure, bait, rod) is how fish
 * and JSON files refer to it, so it must be unique, and it must not be all
 * digits (a command target that is all digits is read as an id).
 * GLOB '*[^0-9]*' is true when the text has at least one non-digit.
 * We use a macro to literally swap 'NAME*_COLUMN' to the text after it. */
/** @brief The name column every shared table declares, with its rules. */
#define NAME_COLUMN                                           \
    "    name                   TEXT NOT NULL UNIQUE CHECK (" \
    "name = trim(name) AND name GLOB '*[^0-9]*'),"

/* Every LibreFish table receives one CREATE TABLE statement per string. We
 * reach over the C99 4095 character string limitations when trying to use
 * a single const char string variable, so we break up the list to one
 * string per table which also allows for debugging the exact statement that
 * failed. Ends with a NULL sentinel to loop over in the caller function.
 *
 * The word lists in the CHECK rules must match the word table in words.c,
 * which gives each word its meaning for --help and error hints.
 * tests/smoke/check_words.py checks that the two agree.
 *
 * Two kinds of tables hang off the fish table:
 *   - shared tables (families, genera, lures, baits, rods): one row is used
 *     by many fish, has its own unique name and is edited on its own
 *     ('librefish lure modify ...'). Fish link to them by name.
 *   - owned tables (geo_areas, images): a row belongs to exactly one owner
 *     and is deleted with it (ON DELETE CASCADE). They are edited as part
 *     of their owner's JSON, where a given list replaces the old one. */

/*   Note that with some of the fish table entries (the 'main' table), we
 *   are using TEXT values and converting them to lowercase and trimming
 *   them for consistency as these are not expecting long sentances or
 *   grammatically-correct sentence strings, but rather a list of words. */
/**
 * @brief The CREATE TABLE statements of the schema, one per string, ending
 *        with NULL. librefish_db_schema_init() runs them in order.
 */
static const char *const SCHEMA_STATEMENTS[] = {
    /* ---- Shared tables ---- */
    /* One row is being used by many fish, each has a unique name */

    "CREATE TABLE families ("
    "    id                     INTEGER PRIMARY KEY," NAME_COLUMN
    "    description            TEXT"
    ");",

    "CREATE TABLE genera ("
    "    id                     INTEGER PRIMARY KEY," NAME_COLUMN
    "    description            TEXT"
    ");",

    "CREATE TABLE baits ("
    "    id                     INTEGER PRIMARY KEY," NAME_COLUMN
    "    bait_type              TEXT CHECK (bait_type IN ('live', 'dead', "
    "'cut', 'prepared', 'plant')),"
    "    description            TEXT"
    ");",

    /* Lures weights are in grams, running depth in meters */
    "CREATE TABLE lures ("
    "    id                     INTEGER PRIMARY KEY," NAME_COLUMN
    "    lure_type              TEXT CHECK (lure_type IN ('crankbait', "
    "'jerkbait', 'spinnerbait', 'buzzbait', 'spinner', 'spoon', 'jig', "
    "'soft_plastic', 'swimbait', 'topwater', 'blade_bait', 'fly', "
    "'other')),"
    "    weight_min             REAL CHECK (weight_min > 0 AND weight_min <= "
    "2000),"
    "    weight_max             REAL CHECK (weight_max > 0 AND weight_max <= "
    "2000),"
    "    running_depth_min      REAL CHECK (running_depth_min >= 0 AND "
    "running_depth_min <= 100),"
    "    running_depth_max      REAL CHECK (running_depth_max >= 0 AND "
    "running_depth_max <= 100),"
    "    description            TEXT,"
    /*   A NULL on either side passes, so only a given pair is compared */
    "    CHECK (weight_min <= weight_max),"
    "    CHECK (running_depth_min <= running_depth_max)"
    ");",

    /* Rod setups are a rod with its reel, line, leader and hooks, shared
     * by every fish that it generally suits. Notes about rods:
     *   - Lengths are in centimeters, lure weights in grams, line and leader
     *     test in kilograms.
     *   - Fly line weight is the AFFTA number (1-15).
     *   - Hook sizes use the angler's scale, smallest to largest:
     *     32 ... 1, then 1/0 ... 20/0. */
    "CREATE TABLE rods ("
    "    id                     INTEGER PRIMARY KEY," NAME_COLUMN
    "    reel_type              TEXT CHECK (reel_type IN ('spinning', "
    "'baitcasting', 'spincast', 'conventional', 'fly', 'none')),"
    "    technique              TEXT CHECK (technique = "
    "lower(trim(technique))),"
    "    rod_length_min         REAL CHECK (rod_length_min > 0 AND "
    "rod_length_min <= 1000),"
    "    rod_length_max         REAL CHECK (rod_length_max > 0 AND "
    "rod_length_max <= 1000),"
    "    lure_weight_min        REAL CHECK (lure_weight_min > 0 AND "
    "lure_weight_min <= 2000),"
    "    lure_weight_max        REAL CHECK (lure_weight_max > 0 AND "
    "lure_weight_max <= 2000),"
    "    line_type              TEXT CHECK (line_type IN ('monofilament', "
    "'fluorocarbon', 'braid', 'fly_line')),"
    "    line_test_min          REAL CHECK (line_test_min > 0 AND "
    "line_test_min <= 500),"
    "    line_test_max          REAL CHECK (line_test_max > 0 AND "
    "line_test_max <= 500),"
    "    fly_line_weight_min    INTEGER CHECK (fly_line_weight_min BETWEEN 1 "
    "AND 15),"
    "    fly_line_weight_max    INTEGER CHECK (fly_line_weight_max BETWEEN 1 "
    "AND 15),"
    "    leader_type            TEXT CHECK (leader_type IN ('monofilament', "
    "'fluorocarbon', 'wire')),"
    "    leader_test            REAL CHECK (leader_test > 0 AND leader_test <= "
    "500),"
    "    hook_type              TEXT CHECK (hook_type IN ('j', 'circle', "
    "'octopus', 'treble', 'aberdeen', 'worm', 'jig', 'other')),"
    "    hook_size_min          TEXT CHECK (hook_size_min IN (" HOOK_SIZES ")),"
    "    hook_size_max          TEXT CHECK (hook_size_max IN (" HOOK_SIZES ")),"
    "    description            TEXT,"
    "    CHECK (rod_length_min <= rod_length_max),"
    "    CHECK (lure_weight_min <= lure_weight_max),"
    "    CHECK (line_test_min <= line_test_max),"
    "    CHECK (fly_line_weight_min <= fly_line_weight_max)"
    ");",

    /* ---- Primary data table ---- */
    /* Organized and separated as various subgroups (species/identity,
     * habitat/activity, etc) purely for code readability. */

    "CREATE TABLE fish ("
    /* Species and Identity */
    "    id                     INTEGER PRIMARY KEY,"
    "    scientific_name        TEXT NOT NULL UNIQUE CHECK ("
    "scientific_name GLOB '*[^0-9]*'),"
    "    common_name            TEXT NOT NULL,"
    "    description            TEXT,"
    "    identification         TEXT," /* How to recognize the fish */
    /*   When these rows (relational) are deleted, the rows stay but are set
     *   back to NULL so that deleting a family of fish never actually deletes
     *   the fish in it */
    "    family_id              INTEGER REFERENCES families(id) ON DELETE SET "
    "NULL,"
    "    genus_id               INTEGER REFERENCES genera(id) ON DELETE SET "
    "NULL,"
    "    color                  TEXT,"
    "    other_names            TEXT,"
    /* Habitat and Activity */
    "    habitat                TEXT,"
    "    habitat_type           TEXT CHECK (habitat_type IN ('reef', "
    "'kelp_forest', 'riverine', 'estuary', 'open_ocean', 'lake', 'pond', "
    "'wetland', 'mangrove')),"
    /*   'marine' is salt water - sea, ocean */
    "    water_type             TEXT CHECK (water_type IN ('marine', "
    "'freshwater', 'brackish')),"
    /*   Diadromous fish (anadromous, catadromous, amphidromous) move
     *   between salt and fresh water, the others stay in one kind */
    "    migration              TEXT CHECK (migration IN ('anadromous', "
    "'catadromous', 'amphidromous', 'potamodromous', 'oceanodromous', "
    "'non_migratory')),"
    /*   Range where the fish are most active or where they thrive in */
    "    water_temp_min         REAL CHECK (water_temp_min BETWEEN -5 AND 50),"
    "    water_temp_max         REAL CHECK (water_temp_max BETWEEN -5 AND 50),"
    /*   Depth range in meters */
    "    depth_min              REAL CHECK (depth_min >= 0 AND depth_min <= "
    "11000),"
    "    depth_max              REAL CHECK (depth_max >= 0 AND depth_max <= "
    "11000),"
    /*   Common structures that the fish may be found near, for example:
     *   'weeds', 'docks', 'rocks', 'drop-offs', 'timber', 'wreckage'.
     *   Since most fish can be categorized as being found near several of
     *   the different types of structures, we allow the data to be a
     *   lowercase mix of these recommended options and more as the user
     *   sees fit (not strict). */
    "    structure              TEXT CHECK ("
    "structure = lower(trim(structure))),"
    "    activity               TEXT CHECK (activity IN ('diurnal', "
    "'nocturnal', 'crepuscular', 'cathemeral', 'matutinal', 'vespertine')),"
    "    active_months          INTEGER,"
    /* Behavior */
    "    behavior               TEXT,"
    "    speed_min              REAL CHECK (speed_min >= 0 AND speed_min <= "
    "150),"
    "    speed_max              REAL CHECK (speed_max > 0 AND speed_max <= "
    "150),"
    "    social_structure       TEXT CHECK (social_structure IN ('solitary', "
    "'shoaling', 'schooling', 'family_groups')),"
    "    hunting_strategy       TEXT CHECK (hunting_strategy IN ('ambush', "
    "'pursuit', 'stalking', 'grazing', 'filter_feeding', 'foraging')),"
    /* Feeding */
    "    feeding                TEXT,"
    "    feeding_zone           TEXT CHECK (feeding_zone IN ('benthic', "
    "'demersal', 'benthopelagic', 'pelagic', 'surface')),"
    "    diet                   TEXT CHECK (diet IN ('piscivore', "
    "'invertivore', 'insectivore', 'planktivore', 'herbivore', "
    "'detritivore', 'omnivore')),"
    /* Catching */
    "    catching               TEXT,"
    "    catchability           INTEGER CHECK (catchability BETWEEN 1 AND 10),"
    "    fight                  INTEGER CHECK (fight BETWEEN 1 AND 10),"
    "    caught_from_land       INTEGER CHECK (caught_from_land IN (0,1)),"
    /*   A plain text list of techniques that can be used, such as (but not
     *   limited to): 'casting', 'trolling', 'jigging', 'bottom_fishing',
     *   'fly_fishing', 'ice_fishing', 'surf_casting', 'drift_fishing'.
     *   Same concept applies here as with the 'structures' field (above) */
    "    catching_techniques    TEXT CHECK ("
    "catching_techniques = lower(trim(catching_techniques))),"
    "    other_gear             TEXT CHECK (other_gear = "
    "lower(trim(other_gear))),"
    "    handling               TEXT,"
    "    danger                 TEXT CHECK (danger IN ('harmless', "
    "'injury', 'venomous', 'electric')),"
    "    edibility              TEXT,"
    "    edibility_status       TEXT CHECK (edibility_status IN ('edible', "
    "'edible_with_caution', 'not_recommended', 'inedible')),"
    /* Size and Measurement */
    "    size                   TEXT,"
    "    common_weight_min      REAL CHECK (common_weight_min > 0 AND "
    "common_weight_min <= 25000),"
    "    common_weight_max      REAL CHECK (common_weight_max > 0 AND "
    "common_weight_max <= 25000),"
    "    record_weight          REAL CHECK (record_weight > 0 AND "
    "record_weight <= 25000),"
    "    common_length_min      REAL CHECK (common_length_min > 0 AND "
    "common_length_min <= 2500),"
    "    common_length_max      REAL CHECK (common_length_max > 0 AND "
    "common_length_max <= 2500),"
    "    record_length          REAL CHECK (record_length > 0 AND "
    "record_length <= 2500),"
    /*   Measured in years */
    "    lifespan               INTEGER CHECK (lifespan BETWEEN 1 AND 1000),"

    /* Conservation */
    "    conservation           TEXT,"
    "    population_level       TEXT CHECK (population_level IN ('LC', 'NT', "
    "'VU', 'EN', 'CR', 'EW', 'EX', 'DD', 'NE')),"
    "    rarity                 INTEGER CHECK (rarity BETWEEN 1 AND 10),"
    /* Database entry records */
    "    sources                TEXT,"
    "    date_added             TEXT,"
    "    date_updated           TEXT,"
    "    CHECK (depth_min <= depth_max),"
    "    CHECK (water_temp_min <= water_temp_max),"
    "    CHECK (speed_min <= speed_max),"
    "    CHECK (common_weight_min <= common_weight_max),"
    "    CHECK (common_length_min <= common_length_max)"
    ");",

    /* ---- Owned tables ---- */
    /* Each row belongs to one owner and is deleted with it */

    /* A circular, general geographic area where a fish is found. The radius
     * value can be used to grow or reduce certain map points for marking a
     * specific location where fish are found locally rather than generally.
     * For example, you could have a LAT + LONG value with a 5 meter radius
     * marked on a pond that is local to you, and use the 'lable' and
     * 'country' fields to describe what that spot is. */
    "CREATE TABLE geo_areas ("
    "    id                     INTEGER PRIMARY KEY,"
    "    fish_id                INTEGER NOT NULL REFERENCES fish(id) ON DELETE "
    "CASCADE,"
    "    latitude               REAL NOT NULL CHECK ("
    "latitude BETWEEN -90 AND 90),"
    "    longitude              REAL NOT NULL CHECK ("
    "longitude BETWEEN -180 AND 180),"
    "    radius_meters          REAL CHECK ("
    "radius_meters > 0 AND radius_meters < 100000),"
    "    label                  TEXT,"
    "    country                TEXT"
    ");",

    /* Every image of every fish, lure, bait and rod. Each image has exactly
     * one owner - one of the four owner columns is set, the others are NULL.
     * A real column per owner keeps the foreign key and the cascade, which
     * a generic "owner_type, owner_id" pair could not. The role says which
     * image it is; extra photos keep their order by id, since a new row
     * always gets a higher id. Again, as noted in the documentation, ids
     * are not relied upon for import/export operations because they are
     * assigned by order of input tracked by SQLite and are inconsistent
     * when migrating across databases. */
    "CREATE TABLE images ("
    "    id                     INTEGER PRIMARY KEY,"
    "    fish_id                INTEGER REFERENCES fish(id) ON DELETE CASCADE,"
    "    lure_id                INTEGER REFERENCES lures(id) ON DELETE CASCADE,"
    "    bait_id                INTEGER REFERENCES baits(id) ON DELETE CASCADE,"
    "    rod_id                 INTEGER REFERENCES rods(id) ON DELETE CASCADE,"
    "    role                   TEXT NOT NULL CHECK (role IN ('thumbnail', "
    "'primary_photo', 'photo')),"
    "    blob                   BLOB NOT NULL,"
    "    filename               TEXT NOT NULL,"
    "    mime                   TEXT NOT NULL CHECK (mime IN ('image/png', "
    "'image/jpeg', 'image/webp')),"
    "    caption                TEXT,"
    /*   SQLite comparison is a number of 1 or 0, adding the four table
     *   columns tells us the count of how many owner columns are set,
     *   and = 1 demands at least exactly 1 is set. */
    "    CHECK ((fish_id IS NOT NULL) + (lure_id IS NOT NULL) + "
    "(bait_id IS NOT NULL) + (rod_id IS NOT NULL) = 1)"
    ");",

    /*   At most one thumbnail and one primary photo per owner. A partial
     *   index (WHERE ...) only holds the rows that match, so the extra
     *   photos are not limited by it. */
    "CREATE UNIQUE INDEX images_fish_single ON images (fish_id, role) "
    "WHERE fish_id IS NOT NULL AND role <> 'photo';",

    "CREATE UNIQUE INDEX images_lure_single ON images (lure_id, role) "
    "WHERE lure_id IS NOT NULL AND role <> 'photo';",

    "CREATE UNIQUE INDEX images_bait_single ON images (bait_id, role) "
    "WHERE bait_id IS NOT NULL AND role <> 'photo';",

    "CREATE UNIQUE INDEX images_rod_single ON images (rod_id, role) "
    "WHERE rod_id IS NOT NULL AND role <> 'photo';",

    /*   Primary key already guarantees no two rows can share an id, the
     *   CHECK additionally guarantees the only id ever allowed is 1 -
     *   so at most one row can ever exist here, enforced by the database
     *   itself. Official term for this is a "Singleton table." */
    "CREATE TABLE db_info ("
    "    id                      INTEGER PRIMARY KEY CHECK (id = 1),"
    "    schema_version          INTEGER NOT NULL,"
    "    last_rebuild_timestamp  TEXT NOT NULL"
    ");",

    /* ---- Links from fish to the shared tables ---- */
    /* Two ids per row, many-to-many relationship */
    "CREATE TABLE fish_baits ("
    "    fish_id INTEGER NOT NULL REFERENCES fish(id) ON DELETE CASCADE,"
    "    bait_id INTEGER NOT NULL REFERENCES baits(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (fish_id, bait_id)"
    ");",

    "CREATE TABLE fish_lures ("
    "    fish_id INTEGER NOT NULL REFERENCES fish(id) ON DELETE CASCADE,"
    "    lure_id INTEGER NOT NULL REFERENCES lures(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (fish_id, lure_id)"
    ");",

    "CREATE TABLE fish_rods ("
    "    fish_id INTEGER NOT NULL REFERENCES fish(id) ON DELETE CASCADE,"
    "    rod_id  INTEGER NOT NULL REFERENCES rods(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (fish_id, rod_id)"
    ");",

    /*   Look-alike species, easy to mistake for each other. One row per
     *   link, owned by the fish that named the other (fish_id); reading
     *   checks both columns, so each fish still shows the other. A link
     *   stays while either fish names it. */
    "CREATE TABLE fish_similar ("
    "    fish_id    INTEGER NOT NULL REFERENCES fish(id) ON DELETE CASCADE,"
    "    similar_id INTEGER NOT NULL REFERENCES fish(id) ON DELETE CASCADE,"
    "    PRIMARY KEY (fish_id, similar_id),"
    "    CHECK (fish_id <> similar_id)"
    ");",

    NULL};

/**
 * @brief Writes db_info's single row: the schema version and the time the
 *        database was made (UTC).
 * @param db An open connection, with the tables just created.
 * @return true on success, false on failure (SQLite keeps the reason).
 * @par Callers
 *      db.c: librefish_db_schema_init()
 */
static bool write_db_info(sqlite3 *db)
{
    const char *sql = "INSERT INTO db_info (id, schema_version,"
                      "last_rebuild_timestamp) VALUES (1, ?, ?);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    /* Same timestamp format as date_added or date_updated */
    time_t now = time(NULL);
    struct tm *tm_info = gmtime(&now);
    char timestamp[32];

    strftime(timestamp, sizeof(timestamp), "%Y-%m-%d %H:%M:%S", tm_info);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    sqlite3_bind_int(stmt, 1, LIBREFISH_SCHEMA_VERSION);
    sqlite3_bind_text(stmt, 2, timestamp, -1, SQLITE_TRANSIENT);

    int step_result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (step_result != SQLITE_DONE) {
        printty_debug("failed to write db_info: %s\n", sqlite3_errmsg(db));
        return false;
    }

    return true;
}

bool librefish_db_schema_init(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return false;
    }

    int index = 0;
    while (SCHEMA_STATEMENTS[index] != NULL) {
        const char *statement = SCHEMA_STATEMENTS[index];
        printty_debug("SQL statement to issue (pre-processing): %s\n",
                      statement);

        char *errmsg = NULL;
        if (sqlite3_exec(db, statement, NULL, NULL, &errmsg) != SQLITE_OK) {
            printty_debug("failed to initialize schema: %s\n", errmsg);
            sqlite3_free(errmsg);
            return false;
        }

        index++;
    }

    return write_db_info(db);
}

int librefish_db_schema_version(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return -1;
    }

    const char *sql = "SELECT schema_version FROM db_info WHERE id = 1;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return -1;
    }

    int version = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        version = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt);
    return version;
}

table_check_result_t librefish_db_schema_check_status(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return TABLES_CHECK_FAILED;
    }

    /* Used to check and verify the state of the database tables, used
     * before attempting to overwrite and existing database by initializing
     * a new one - which would be very uncommon. */
    sqlite3_stmt *stmt = NULL;

    const char *sql = "SELECT COUNT(*) FROM sqlite_master WHERE type='table';";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement\n");
        return TABLES_CHECK_FAILED;
    }

    int table_count = 0;

    /* We are expecting the sqlite_master table to provide us with one row
     * back to verify tables for the database schema are present */
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        /* 0-based, NOT 1-indexed like bind is */
        table_count = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt);

    if (table_count > 0) {
        printty_debug("number of tables present in database: %i\n",
                      table_count);
        return TABLES_PRESENT;
    }

    printty_debug("tables are absent from database: %i\n", table_count);
    return TABLES_ABSENT;
}

/*
 * ======================================== Schema questions (no fish data)
 */

/**
 * @brief Tells whether a name is one of the data tables, so it can be put
 *        into SQL text safely (librefish_db_table_count_entries()).
 * @param table The name to check.
 * @return true for baits, families, fish, genera, geo_areas, images, lures
 *         or rods.
 * @par Callers
 *      db.c: librefish_db_table_count_entries()
 */
static bool table_is_valid(const char *table)
{
    if (table == NULL) {
        printty_debug("invalid input parameter: (const char *)table\n");
        return false;
    }

    /* These are the primary (non-join) tables with applicable data. Due
     * to the simple fact SQLite can't bind table names from text the
     * same way as values, we always check against a fixed, verifiable
     * rather than to allow random data to pass to future snprintf()
     * calls and string buffer writes */
    const char *tables[] = {
        "baits",     "families", "fish",  "genera",
        "geo_areas", "images",   "lures", "rods",
    };

    int num_tables = sizeof(tables) / sizeof(tables[0]);

    for (int i = 0; i < num_tables; i++) {
        if (strcmp(table, tables[i]) == 0) {
            return true;
        }
    }

    return false;
}

field_type_t librefish_db_field_type(sqlite3 *db, const char *field)
{
    if (db == NULL || field == NULL) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (const char *)field\n");
        return FIELD_TYPE_UNKNOWN;
    }

    field_type_t result = FIELD_TYPE_UNKNOWN;
    const char *sql = "PRAGMA table_info(fish);";
    /*
     * printty_debug("SQL statement to issue (pre-processing): %s\n", sql);
     */

    sqlite3_stmt *stmt = NULL;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return result;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *field_name = (const char *)sqlite3_column_text(stmt, 1);
        const char *field_type = (const char *)sqlite3_column_text(stmt, 2);

        if (strcmp(field, field_name) == 0) {
            if (strcmp(field_type, "INTEGER") == 0) {
                result = FIELD_TYPE_INTEGER;
                break;
            } else if (strcmp(field_type, "TEXT") == 0) {
                result = FIELD_TYPE_TEXT;
                break;
            } else if (strcmp(field_type, "REAL") == 0) {
                result = FIELD_TYPE_REAL;
                break;
            }
        }
    }

    sqlite3_finalize(stmt);
    return result;
}

bool librefish_db_field_is_valid(sqlite3 *db, const char *field)
{
    if (db == NULL || field == NULL) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (const char *)field\n");
        return false;
    }

    const char *sql = "PRAGMA table_info(fish);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    bool found = false;

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to preprare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *col_name = (const char *)sqlite3_column_text(stmt, 1);

        if (strcmp(col_name, field) == 0) {
            found = true;
            break;
        }
    }

    sqlite3_finalize(stmt);
    return found;
}

bool librefish_db_field_is_image(const char *field)
{
    if (field == NULL) {
        printty_debug("invalid input parameter: (const char *)field\n");
        return false;
    }

    return (strcmp(field, "thumbnail") == 0) ||
           (strcmp(field, "primary_photo") == 0);
}

bool librefish_db_list_field_is_valid(sqlite3 *db, const char *field)
{
    return librefish_db_field_is_image(field) ||
           librefish_db_field_is_valid(db, field);
}

bool librefish_db_field_is_relationship(const char *field)
{
    if (field == NULL) {
        printty_debug("invalid input parameter: (const char *)field\n");
        return false;
    }

    const char *relationship_fields[] = {"baits", "lures", "rods", "geo"};

    int num_fields =
        sizeof(relationship_fields) / sizeof(relationship_fields[0]);
    for (int i = 0; i < num_fields; i++) {
        if (strcmp(field, relationship_fields[i]) == 0) {
            return true;
        }
    }

    return false;
}

/*
int librefish_db_field_count(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return -1;
    }

    sqlite3_stmt *stmt = NULL;
    const char *sql = "PRAGMA table_info(fish);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return -1;
    }

    int field_count = 0;

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        field_count++;
    }

    sqlite3_finalize(stmt);
    return field_count;
}
*/

int librefish_db_table_count_all(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return -1;
    }

    sqlite3_stmt *stmt = NULL;
    const char *sql = "SELECT COUNT(*) FROM sqlite_master WHERE type='table';";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return -1;
    }

    int table_count = 0;

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        /* 0-based, NOT 1-indexed like bind is */
        table_count = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt); /* cleanup */
    return table_count;
}

int librefish_db_table_count_entries(sqlite3 *db, const char *table)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return -1;
    }

    if (table == NULL || !table_is_valid(table)) {
        printty_debug("invalid table name provided\n");
        return -1;
    }

    char sql[64];
    snprintf(sql, sizeof(sql), "SELECT COUNT(*) FROM %s;", table);
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);
    /* n >= (int)sizeof(sql) truncation check for less-constrained input */

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return -1;
    }

    int count = 0;

    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt);
    return count;
}

cJSON *librefish_db_list_tables(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return NULL;
    }

    sqlite3_stmt *stmt = NULL;
    const char *sql =
        "SELECT name FROM sqlite_master WHERE type='table' ORDER BY name;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    cJSON *root = NULL;
    root = cJSON_CreateArray();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char *name = sqlite3_column_text(stmt, 0);
        cJSON_AddItemToArray(root, cJSON_CreateString((const char *)name));
    }

    sqlite3_finalize(stmt);
    return root;
}

cJSON *librefish_db_list_fields(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return NULL;
    }

    const char *sql = "PRAGMA table_info(fish);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    cJSON *root = NULL;
    root = cJSON_CreateArray();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        /*
         * SQLite PRAGMA table_info documented shaped:
         * index      column         meaning
         * 0          cid            column's position number in table
         * 1          name           column name
         * 2          type           column's declared SQL type
         * 3          notnull        1 if NOT NULL, 0 otherwise
         * 4          dflt_value     the column's default value or NULL
         * 5          pk             1 if part of the primary key, 0 otherwise
         */

        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        const char *type = (const char *)sqlite3_column_text(stmt, 2);

        cJSON *row = NULL;
        row = cJSON_CreateObject();
        cJSON_AddStringToObject(row, name, type);
        cJSON_AddItemToArray(root, row);
    }

    sqlite3_finalize(stmt);
    return root;
}

cJSON *librefish_db_build_template_json(sqlite3 *db)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return NULL;
    }

    const char *sql = "PRAGMA table_info(fish);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    const char *skip_columns[] = {"id", "date_added", "date_updated",
                                  "family_id", "genus_id"};
    int num_skip = sizeof(skip_columns) / sizeof(skip_columns[0]);
    cJSON *root = cJSON_CreateObject();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char *name = (const char *)sqlite3_column_text(stmt, 1);
        bool skip = false;

        for (int i = 0; i < num_skip; i++) {
            if (strcmp(name, skip_columns[i]) == 0) {
                skip = true;
                break;
            }
        }

        if (!skip) {
            cJSON_AddNullToObject(root, name);
        }
    }

    sqlite3_finalize(stmt);

    const char *pseudo_fields[] = {
        "family",          "genus", "baits",     "lures",         "rods",
        "similar_species", "geo",   "thumbnail", "primary_photo", "photos"};
    int num_pseudo = sizeof(pseudo_fields) / sizeof(pseudo_fields[0]);
    for (int i = 0; i < num_pseudo; i++) {
        cJSON_AddNullToObject(root, pseudo_fields[i]);
    }

    return root;
}

/*
 * ====================================================== Rows of any table
 */

void librefish_db_row_to_json(sqlite3_stmt *stmt, cJSON *row, bool skip_null)
{
    int ncols = sqlite3_column_count(stmt);

    /* Read an unknown set of columns at runtime */
    for (int i = 0; i < ncols; i++) {
        const char *colname = sqlite3_column_name(stmt, i);

        /* Don't output nulls for situations such as 'export', where we
         * are expecting the output in an exact format that could be
         * re-imported (cannot have NULL values on import) */
        if (skip_null && sqlite3_column_type(stmt, i) == SQLITE_NULL) {
            continue;
        }

        switch (sqlite3_column_type(stmt, i)) {
        case SQLITE_INTEGER:
            cJSON_AddNumberToObject(row, colname, sqlite3_column_int(stmt, i));
            break;
        case SQLITE_FLOAT:
            cJSON_AddNumberToObject(row, colname,
                                    sqlite3_column_double(stmt, i));
            break;
        case SQLITE_TEXT:
            cJSON_AddStringToObject(row, colname,
                                    (const char *)sqlite3_column_text(stmt, i));
            break;
        case SQLITE_BLOB:
            break;
        case SQLITE_NULL:
            cJSON_AddNullToObject(row, colname);
            break;
        }
    }
}

/**
 * @brief Binds one resolved value at a statement position, with the bind
 *        call its type needs.
 * @param stmt     The prepared statement.
 * @param position The parameter position (SQLite counts from 1).
 * @param field    The value.
 * @return false on a bind failure or an unknown type.
 * @par Callers
 *      db.c: librefish_db_insert_row(), db.c: librefish_db_update_row()
 */
static bool bind_field(sqlite3_stmt *stmt, int position,
                       const resolved_field_t *field)
{
    switch (field->type) {
    case FIELD_TYPE_INTEGER:
        return sqlite3_bind_int64(stmt, position, field->int_value) ==
               SQLITE_OK;
    case FIELD_TYPE_REAL:
        return sqlite3_bind_double(stmt, position, field->real_value) ==
               SQLITE_OK;
    case FIELD_TYPE_TEXT:
        return sqlite3_bind_text(stmt, position, field->text_value, -1,
                                 SQLITE_TRANSIENT) == SQLITE_OK;
    case FIELD_TYPE_BLOB:
        return sqlite3_bind_blob(stmt, position, field->blob_value,
                                 (int)field->blob_size,
                                 SQLITE_TRANSIENT) == SQLITE_OK;
    case FIELD_TYPE_UNKNOWN:
        break;
    }

    printty_debug("an attempt to bind an unknown or unverified data type "
                  "occurred for field: %s\n",
                  field->column);
    return false;
}

/**
 * @brief Appends text to a NUL-terminated buffer.
 * @param buf  The buffer.
 * @param size The size of @p buf.
 * @param text The text to add.
 * @return false when it does not fit (the buffer then holds part of it).
 * @par Callers
 *      db.c: librefish_db_insert_row(), db.c: librefish_db_update_row(),
 *      help.c: librefish_help_overview()
 */
static bool append(char *buf, size_t size, const char *text)
{
    /* Each time, get the memory address of '\0' to start writing the text
     * at that point */
    size_t used = strlen(buf);
    int n = snprintf(buf + used, size - used, "%s", text);
    return n >= 0 && (size_t)n < size - used;
}

/**
 * @brief The current UTC time as "YYYY-MM-DD HH:MM:SS", the format of
 *        date_added and date_updated.
 * @param out      Receives the text.
 * @param out_size The size of @p out (20 bytes or more).
 * @par Callers
 *      db.c: librefish_db_insert_row(), db.c: librefish_db_update_row()
 */
static void make_timestamp(char *out, size_t out_size)
{
    time_t now = time(NULL);
    struct tm *tm_info = gmtime(&now);
    strftime(out, out_size, "%Y-%m-%d %H:%M:%S", tm_info);
}

bool librefish_db_insert_row(sqlite3 *db, const char *table,
                             const resolved_field_t *fields, int field_count,
                             bool stamp_dates)
{
    if (db == NULL || table == NULL || (field_count < 1 && !stamp_dates)) {
        printty_debug("invalid input parameter(s) for a new row\n");
        return false;
    }

    /* The column names come from the program's own tables (checked
     * against the schema before they get here), never typed SQL; every
     * value is bound with '?' */
    char columns[2048] = "";
    char marks[512] = "";

    for (int i = 0; i < field_count; i++) {
        if (fields[i].type == FIELD_TYPE_TEXT && fields[i].text_value != NULL &&
            strlen(fields[i].text_value) > LIBREFISH_TEXT_MAX) {
            printty_debug("value for %s is too long (limit %d bytes)\n",
                          fields[i].column, LIBREFISH_TEXT_MAX);
            return false;
        }

        if (!append(columns, sizeof(columns), i > 0 ? ", " : "") ||
            !append(columns, sizeof(columns), fields[i].column) ||
            !append(marks, sizeof(marks), i > 0 ? ", ?" : "?")) {
            printty_debug("too many columns for one statement\n");
            return false;
        }
    }

    if (stamp_dates) {
        append(columns, sizeof(columns),
               field_count > 0 ? ", date_added, date_updated"
                               : "date_added, date_updated");
        append(marks, sizeof(marks), field_count > 0 ? ", ?, ?" : "?, ?");
    }

    char sql[4096];
    int n = snprintf(sql, sizeof(sql), "INSERT INTO %s (%s) VALUES (%s);",
                     table, columns, marks);
    if (n < 0 || (size_t)n >= sizeof(sql)) return false;
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    /* SQLite starts at 1, not 0, meaning we add 1 to advance */
    for (int i = 0; i < field_count; i++) {
        if (!bind_field(stmt, i + 1, &fields[i])) {
            sqlite3_finalize(stmt);
            return false;
        }
    }

    if (stamp_dates) {
        char timestamp[32];
        make_timestamp(timestamp, sizeof(timestamp));
        sqlite3_bind_text(stmt, field_count + 1, timestamp, -1,
                          SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, field_count + 2, timestamp, -1,
                          SQLITE_TRANSIENT);
    }

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok)
        printty_debug("failed to insert into %s: %s\n", table,
                      sqlite3_errmsg(db));

    sqlite3_finalize(stmt);
    return ok;
}

bool librefish_db_update_row(sqlite3 *db, const char *table,
                             const resolved_field_t *fields, int field_count,
                             char null_columns[][128], int null_count, int id,
                             bool stamp_dates)
{
    if (db == NULL || table == NULL || id < 0) {
        printty_debug("invalid input parameter(s) for a row update\n");
        return false;
    }

    if (field_count < 1 && null_count < 1 && !stamp_dates) {
        printty_debug("failed to detect an entry to modify\n");
        return false;
    }

    char assignments[2048] = "";
    bool first = true;

    for (int i = 0; i < field_count + null_count; i++) {
        const char *column =
            i < field_count ? fields[i].column : null_columns[i - field_count];

        if (i < field_count && fields[i].type == FIELD_TYPE_TEXT &&
            fields[i].text_value != NULL &&
            strlen(fields[i].text_value) > LIBREFISH_TEXT_MAX) {
            printty_debug("value for %s is too long (limit %d bytes)\n", column,
                          LIBREFISH_TEXT_MAX);
            return false;
        }

        if (!append(assignments, sizeof(assignments), first ? "" : ", ") ||
            !append(assignments, sizeof(assignments), column) ||
            !append(assignments, sizeof(assignments), " = ?")) {
            printty_debug("too many columns for one statement\n");
            return false;
        }

        first = false;
    }

    if (stamp_dates) {
        append(assignments, sizeof(assignments),
               first ? "date_updated = ?" : ", date_updated = ?");
    }

    char sql[4096];
    int n = snprintf(sql, sizeof(sql), "UPDATE %s SET %s WHERE id = ?;", table,
                     assignments);
    if (n < 0 || (size_t)n >= sizeof(sql)) return false;
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    int position = 1;
    for (int i = 0; i < field_count; i++) {
        if (!bind_field(stmt, position, &fields[i])) {
            sqlite3_finalize(stmt);
            return false;
        }

        position++;
    }

    /* Parameters that are never bound are NULL, but binding says so */
    for (int i = 0; i < null_count; i++) {
        sqlite3_bind_null(stmt, position);
        position++;
    }

    if (stamp_dates) {
        char timestamp[32];
        make_timestamp(timestamp, sizeof(timestamp));
        sqlite3_bind_text(stmt, position, timestamp, -1, SQLITE_TRANSIENT);
        position++;
    }

    sqlite3_bind_int64(stmt, position, id);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok)
        printty_debug("failed to update %s %i: %s\n", table, id,
                      sqlite3_errmsg(db));

    sqlite3_finalize(stmt);
    return ok;
}

/*
 * ====================================================== Reading fish data
 *
 * Structure: files view.c, export.c, and modify.c ->
 *      librefish_db_get_fish() ->
 *          librefish_db_row_to_json() ->
 *          substitute_names() ->
 *            (enter: db_entity.c)
 *          months_to_array() ->
 *          add_relationships_to_json() ->
 *            (enter: db_entity.c - for baits, lures, rods)
 *          librefish_db_images_to_json()
 *            (enter: db_images.c)
 */

/**
 * @brief Replaces a row's active_months bitmask with the list of month
 *        numbers it holds (bit 0 = January): 0x801 becomes [1, 12].
 *
 * Rows without active_months, or with a value outside 0-4095, are left as
 * they are.
 *
 * @param row A fish row as built by librefish_db_row_to_json().
 * @par Callers
 *      db.c: librefish_db_get_fish(), db.c: librefish_db_list(),
 *      db.c: librefish_db_search()
 */
static void months_to_array(cJSON *row)
{
    cJSON *item = cJSON_GetObjectItem(row, "active_months");

    if (item == NULL || !cJSON_IsNumber(item)) {
        printty_debug(
            "no JSON object item was found matching: 'active_months\n'");
        return;
    }

    /* Store integer bitmasks for months to cheaply compute them rather
     * than using a separate table, input comes in as integer months and
     * converts to bitmask, while util.c has
     * librefish_util_parse_months_json() to handle conversions for the
     * reverse process of returning numerical months back out to the user,
     * and output.c converts them to human-readable month names. */
    double stored = item->valuedouble;
    if (stored < 0 || stored > 4095) {
        printty_debug("provided value is out of acceptable range for months\n");
        return;
    }

    unsigned int mask = (unsigned int)stored;

    cJSON *months = cJSON_CreateArray();
    if (months == NULL) {
        printty_debug("failed to create JSON 'months' array object\n");
        return;
    }

    for (unsigned int i = 0; i < 12; i++) {
        if (mask & (1u << i)) {
            cJSON_AddItemToArray(months, cJSON_CreateNumber((double)(i + 1)));
        }
    }

    cJSON_ReplaceItemInObject(row, "active_months", months);
}

/**
 * @brief Replaces the ids of the shared entries a fish row holds itself
 *        (family_id, genus_id) with their names, under "family" and "genus".
 * @param db        An open connection.
 * @param row       A fish row as built by librefish_db_row_to_json().
 * @param skip_null true to drop a missing or NULL id entirely; false to
 *                  keep it as a JSON null under the new key.
 * @par Callers
 *      db.c: librefish_db_get_fish(), db.c: librefish_db_list(),
 *      db.c: librefish_db_search()
 */
static void substitute_names(sqlite3 *db, cJSON *row, bool skip_null)
{
    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        if (e->link_table != NULL) continue; /* linked, not a fish column */

        cJSON *id_item = cJSON_GetObjectItem(row, e->link_column);
        if (id_item == NULL) continue;

        /* Users never see ids for family and genus (tables) because names
         * are the true public interface due to early design direction.
         * The IDs are only every managed and tracked internally, while
         * users (both in and out) always get the unique name. This is
         * unlike how the fish ID or other entity IDs behave, because
         * the user can interact with those or use the unique name which
         * gets resolved either way internally by
         * librefish_resolve_fish_id() */
        char name[LIBREFISH_NAME_MAX + 1];
        bool found = cJSON_IsNumber(id_item) &&
                     librefish_db_entity_name(db, e, id_item->valueint, name,
                                              sizeof(name));

        cJSON_DeleteItemFromObject(row, e->link_column);

        if (found) {
            cJSON_AddStringToObject(row, e->fish_key, name);
        } else if (!skip_null) {
            cJSON_AddNullToObject(row, e->fish_key);
        }
    }
}

/**
 * @brief Turns a --fields list into the column list of a SELECT, checking
 *        every name; an image slot becomes a subquery that reads its file
 *        name from the images table.
 * @param db       An open connection, to check the names.
 * @param fields   Comma-separated names, as given to --fields.
 * @param out      Receives the column list.
 * @param out_size The size of @p out.
 * @return true when every name is valid and the list fits in @p out.
 * @par Callers
 *      db.c: librefish_db_list(), db.c: librefish_db_search()
 */
static bool csv_to_columns(sqlite3 *db, const char *fields, char *out,
                           size_t out_size)
{
    if (fields == NULL) {
        printty_debug("invalid input parameter: (const char *)fields\n");
        return false;
    }

    /* Buffer holds copy of const field string, size is measured based on
     * the total characters that all of the columns are comprised of */
    char fields_copy[1024];
    char columns[1024] = "";

    snprintf(fields_copy, sizeof(fields_copy), "%s", fields);

    bool first = true; /* Track first to determine where commas start */
    char *token = strtok(fields_copy, ",");

    while (token != NULL) {
        if (!librefish_db_list_field_is_valid(db, token)) {
            printty_debug("invalid field (column) specified: %s\n", token);
            return false;
        }

        /* Building the string for our SQL command statement */
        if (!first) {
            strncat(columns, ", ", sizeof(columns) - strlen(columns) - 1);
        }

        /* An image is not a fish column, so a subquery reads its file name
         * from the images table, under the image's own name - images live
         * in their own table, not in fish columns. */
        const char *column = token;
        if (strcmp(token, "thumbnail") == 0) {
            column = "(SELECT filename FROM images WHERE images.fish_id = "
                     "fish.id AND role = 'thumbnail') AS thumbnail";
        } else if (strcmp(token, "primary_photo") == 0) {
            column = "(SELECT filename FROM images WHERE images.fish_id = "
                     "fish.id AND role = 'primary_photo') AS primary_photo";
        }

        strncat(columns, column, sizeof(columns) - strlen(columns) - 1);
        first = false;
        token = strtok(NULL, ",");
    }

    if (first) {
        printty_debug("no field names passed\n");
        return false;
    }

    /* Write the contents of the local columns string into provided buffer */
    int n = snprintf(out, out_size, "%s", columns);
    if (n < 0 || (size_t)n >= out_size) {
        printty_debug("failed to write column strings into buffer "
                      "(truncation): snprintf() call error\n");
        return false;
    }

    return true;
}

/**
 * @brief Adds a fish's lists to its JSON: baits, lures and rods (names, in
 *        the order they were linked), similar_species (names), and geo
 *        areas (objects, in the order they were added).
 * @param db        An open connection.
 * @param root      The fish's JSON object.
 * @param fish_id   The fish.
 * @param skip_null true to leave out empty lists; false to add them as
 *                  null.
 * @par Callers
 *      db.c: librefish_db_get_fish(), db.c: librefish_db_list(),
 *      db.c: librefish_db_search()
 */
static void add_relationships_to_json(sqlite3 *db, cJSON *root, int fish_id,
                                      bool skip_null)
{
    /* The order of the keys matters here, for import's comparison data checks
     * (comparable() in import.c) which compares this JSON with a file's and
     * requires that the read side and export side agree. */
    for (int i = 0; i < librefish_db_entity_count(); i++) {
        const librefish_entity_t *e = librefish_db_entity_at(i);
        if (e->link_table == NULL) continue;

        cJSON *names = librefish_db_link_names(db, e, fish_id);
        if (names != NULL && cJSON_GetArraySize(names) > 0) {
            cJSON_AddItemToObject(root, e->fish_key, names);
        } else {
            cJSON_Delete(names);
            if (!skip_null) cJSON_AddNullToObject(root, e->fish_key);
        }
    }

    cJSON *similar = librefish_db_similar_names(db, fish_id);
    if (similar != NULL && cJSON_GetArraySize(similar) > 0) {
        cJSON_AddItemToObject(root, "similar_species", similar);
    } else {
        cJSON_Delete(similar);
        if (!skip_null) cJSON_AddNullToObject(root, "similar_species");
    }

    const char *geo_sql =
        "SELECT latitude, longitude, radius_meters, label, country "
        "FROM geo_areas WHERE fish_id = ? ORDER BY id;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", geo_sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, geo_sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return;
    }

    sqlite3_bind_int64(stmt, 1, fish_id);

    cJSON *geo_array = cJSON_CreateArray();
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON *geo_obj = cJSON_CreateObject();
        librefish_db_row_to_json(stmt, geo_obj, skip_null);
        cJSON_AddItemToArray(geo_array, geo_obj);
    }

    sqlite3_finalize(stmt);

    if (cJSON_GetArraySize(geo_array) > 0) {
        cJSON_AddItemToObject(root, "geo", geo_array);
    } else {
        cJSON_Delete(geo_array);
        if (!skip_null) cJSON_AddNullToObject(root, "geo");
    }
}

/* Appends " WHERE a AND b ..." for the filters. Only the program's own
 * names and the six operators go into the text - every value is a '?' */

/**
 * @brief Appends " WHERE a AND b ..." for the --where filters to a SELECT.
 *
 * Only the program's own names (checked columns, table names) and the six
 * operators go into the text; every value is a '?' bound later by
 * bind_filters(), in the same order.
 *
 * @param sql   The statement so far; the conditions are added to it.
 * @param size  The size of @p sql.
 * @param filters The filters.
 * @param count The number of filters.
 * @return false when the statement would not fit in @p sql.
 * @par Callers
 *      db.c: librefish_db_list()
 */
static bool append_filters(char *sql, size_t size,
                           const librefish_filter_t *filters, int count)

{
    /* Both append_ and bind_ filters must walk the filters in the same
     * order because the first writes the question marks and the second
     * fills them by position. */
    for (int i = 0; i < count; i++) {
        const librefish_filter_t *f = &filters[i];
        bool negate = strcmp(f->op, "!=") == 0;
        char condition[1024];

        switch (f->kind) {
        case LIBREFISH_FILTER_VALUE:
            snprintf(condition, sizeof(condition), "%s %s ?", f->column, f->op);
            break;
        case LIBREFISH_FILTER_CONTAINS:
            /* A missing value does not hold the text either */
            snprintf(condition, sizeof(condition),
                     negate ? "(%s IS NULL OR %s NOT LIKE ?)" : "%s LIKE ?",
                     f->column, f->column);
            break;
        case LIBREFISH_FILTER_MONTH:
            snprintf(condition, sizeof(condition),
                     negate ? "(active_months & ?) = 0"
                            : "(active_months & ?) != 0");
            break;
        case LIBREFISH_FILTER_LINKED:
            if (f->entity->link_table != NULL) {
                snprintf(condition, sizeof(condition),
                         "id %s (SELECT l.fish_id FROM %s l JOIN %s e ON e.id "
                         "= l.%s WHERE e.name = ?)",
                         negate ? "NOT IN" : "IN", f->entity->link_table,
                         f->entity->table, f->entity->link_column);
            } else if (negate) {
                snprintf(condition, sizeof(condition),
                         "(%s IS NULL OR %s NOT IN (SELECT id FROM %s WHERE "
                         "name = ?))",
                         f->entity->link_column, f->entity->link_column,
                         f->entity->table);
            } else {
                snprintf(condition, sizeof(condition),
                         "%s IN (SELECT id FROM %s WHERE name = ?)",
                         f->entity->link_column, f->entity->table);
            }

            break;
        }

        size_t used = strlen(sql);
        int n = snprintf(sql + used, size - used, "%s%s",
                         i == 0 ? " WHERE " : " AND ", condition);
        if (n < 0 || (size_t)n >= size - used) return false;
    }

    return true;
}

/**
 * @brief Binds the values of the --where filters, in the order
 *        append_filters() wrote their '?': a month as its bit, a contains
 *        filter as '%text%', other text as is, numbers as numbers.
 * @param stmt    The prepared statement.
 * @param filters The filters.
 * @param count   The number of filters.
 * @par Callers
 *      db.c: librefish_db_list()
 */
static void bind_filters(sqlite3_stmt *stmt, const librefish_filter_t *filters,
                         int count)
{
    /* Both append_ and bind_ filters must walk the filters in the same
     * order because the first writes the question marks and the second
     * fills them by position. */
    for (int i = 0; i < count; i++) {
        const librefish_filter_t *f = &filters[i];
        int position = i + 1;

        if (f->kind == LIBREFISH_FILTER_MONTH) {
            /* Month 1 is bit 0, as active_months stores them */
            sqlite3_bind_int64(stmt, position,
                               (sqlite3_int64)1 << ((int)f->number - 1));
        } else if (f->kind == LIBREFISH_FILTER_CONTAINS) {
            char like[1024];
            snprintf(like, sizeof(like), "%%%s%%", f->text);
            sqlite3_bind_text(stmt, position, like, -1, SQLITE_TRANSIENT);
        } else if (f->text != NULL) {
            sqlite3_bind_text(stmt, position, f->text, -1, SQLITE_TRANSIENT);
        } else {
            sqlite3_bind_double(stmt, position, f->number);
        }
    }
}

int librefish_db_resolve_fish_id(sqlite3 *db, const char *identifier)
{
    if (db == NULL || identifier == NULL) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (int)identifier\n");
        return -1;
    }

    char *endptr;
    long parsed_id = strtol(identifier, &endptr, 10);
    bool is_numeric = (*endptr == '\0' && endptr != identifier);
    const char *sql = is_numeric
                          ? "SELECT id FROM fish WHERE id = ?;"
                          : "SELECT id FROM fish WHERE scientific_name = ?;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return -1;
    }

    if (is_numeric) {
        sqlite3_bind_int64(stmt, 1, parsed_id);
    } else {
        sqlite3_bind_text(stmt, 1, identifier, -1, SQLITE_TRANSIENT);
    }

    int fish_id = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        fish_id = sqlite3_column_int(stmt, 0);
    }

    sqlite3_finalize(stmt);

    if (fish_id == -1) {
        printty_debug("no fish found matching identifier: %s\n", identifier);
    }

    return fish_id;
}

cJSON *librefish_db_get_fish(sqlite3 *db, int fish_id, bool skip_null,
                             bool include_image)
{
    if (db == NULL || fish_id < 0) return NULL;

    const char *sql = "SELECT * FROM fish WHERE id = ?;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %i: %s\n", fish_id,
                      sqlite3_errmsg(db));
        return NULL;
    }

    sqlite3_bind_int64(stmt, 1, fish_id);

    int rc = sqlite3_step(stmt);
    /* if (sqlite3_step(stmt) != SQLITE_ROW) { */
    if (rc == SQLITE_DONE) {
        printty_debug("no fish found matching id: %i\n", fish_id);
        sqlite3_finalize(stmt);
        return NULL;
    }

    if (rc != SQLITE_ROW) {
        printty_debug(
            "failure occurred when trying to match fish id '%i': %s\n", fish_id,
            sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return NULL;
    }

    cJSON *root = cJSON_CreateObject();
    librefish_db_row_to_json(stmt, root, skip_null);

    sqlite3_finalize(stmt);

    cJSON_DeleteItemFromObject(root, "id");
    cJSON_DeleteItemFromObject(root, "date_added");
    cJSON_DeleteItemFromObject(root, "date_updated");

    substitute_names(db, root, skip_null);
    months_to_array(root);
    add_relationships_to_json(db, root, fish_id, skip_null);
    librefish_db_images_to_json(db, root, "fish_id", fish_id, skip_null,
                                include_image);
    return root;
}

cJSON *librefish_db_list(sqlite3 *db, const char *fields, bool skip_null,
                         const librefish_filter_t *filters, int filter_count)
{
    if (db == NULL) {
        printty_debug("invalid input parameter: (sqlite3)db\n");
        return NULL;
    }

    /* Create buffer for dynamic SQL command exec string - the user may
     * input any number or combination of fields as selectors and we have
     * to potentially build the SQL statement around the columns they want. */
    char sql[8192];
    bool full_listing = (fields == NULL || strcmp(fields, "all") == 0);

    if (full_listing) {
        snprintf(sql, sizeof(sql), "SELECT * FROM fish");
    } else {
        char columns[1024] = ""; /* Build new columns list for SQL statement */
        if (!csv_to_columns(db, fields, columns, sizeof(columns))) return NULL;

        int n = snprintf(sql, sizeof(sql), "SELECT %s FROM fish", columns);
        if (n < 0 || (size_t)n >= sizeof(sql)) {
            printty_debug("failed to write column strings into buffer "
                          "(truncation): snprintf() call error\n");
            return NULL;
        }
    }

    if (!append_filters(sql, sizeof(sql), filters, filter_count) ||
        strlen(sql) + 2 >= sizeof(sql)) {
        printty_debug("too many filters for one statement\n");
        return NULL;
    }

    strcat(sql, ";");
    printty_debug("SQL statement to issue (pre-processing): %s\n",
                  (const char *)sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    bind_filters(stmt, filters, filter_count);

    cJSON *root = NULL;
    root = cJSON_CreateArray();

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON *row = NULL;
        row = cJSON_CreateObject();
        librefish_db_row_to_json(stmt, row, skip_null);

        substitute_names(db, row, skip_null);
        months_to_array(row);

        if (full_listing) {
            cJSON *id_item = cJSON_GetObjectItem(row, "id");
            if (id_item != NULL) {
                add_relationships_to_json(db, row, id_item->valueint,
                                          skip_null);
                /* Names and types only, a list never carries image data */
                librefish_db_images_to_json(
                    db, row, "fish_id", id_item->valueint, skip_null, false);
            }
        }

        cJSON_AddItemToArray(root, row);
    }

    sqlite3_finalize(stmt);
    return root;
}

/* search_fields is which columns to match the keyword against (--fields) */
/* display fields is which columns to actually print/display in the output.
 *     display_fields = --fields : Select which fields to display in output
 *     search_fields = --limit : Limit the search to one field in the db */
cJSON *librefish_db_search(sqlite3 *db, const char *keywords,
                           const char *search_field, const char *display_fields,
                           bool disable_glob, bool skip_null)
{
    if (db == NULL || keywords == NULL) {
        printty_debug("invalid input parameter(s): (sqlite3)db | (const char "
                      "*)keywords\n");
        return NULL;
    }

    /* Create buffer for dynamic SQL command exec string - the user may
     * input any number or combination of fields as selectors and we have
     * to potentially build the SQL statement around the columns they want. */
    char sql[2048];
    char pattern[1024];
    const char *search_method = disable_glob ? "LIKE" : "GLOB";
    bool is_family =
        (search_field != NULL && strcmp(search_field, "family") == 0);
    bool is_genus =
        (search_field != NULL && strcmp(search_field, "genus") == 0);

    /* When globbing is specifically disabled, fallback to using
     * the SQL 'LIKE' operations, we pre-modify the search pattern
     * to enclose it in wildcard characters so the user doesn't have
     * to worry about it; primarily targeted towards downstream
     * endpoints and queries such as the WebUI */
    if (disable_glob) {
        snprintf(pattern, sizeof(pattern), "%%%s%%", keywords);
    } else {
        /* Add keyword parameter string into the buffer, we expect
         * the user to include their glob characters directly in the
         * string query (like --name "*Bass*"); primarily targeted
         * specifically for using the CLI utilities */
        snprintf(pattern, sizeof(pattern), "%s", keywords);
    }

    printty_debug("current keyword search pattern buffer: %s\n", pattern);
    printty_debug("search method set: %s\n", search_method);

    /* search_field would be the exact same pattern as db_list, where
     * we are only searching *against* certain columns (limiting by columns),
     * If search fields is NULL, we search against pre-defined columns */

    /* Set and use default columns to retrieve for searches */
    char display_fields_str[1024];
    size_t display_fields_size = sizeof(display_fields_str);
    int resolved_id = -1;

    if (search_field == NULL) {
        if (display_fields != NULL) {
            /* No debug statement, function handles its own output */
            if (!csv_to_columns(db, display_fields, display_fields_str,
                                display_fields_size)) {
                return NULL;
            }

            snprintf(sql, sizeof(sql),
                     "SELECT %s FROM fish WHERE common_name %s ? OR "
                     "scientific_name %s ? OR description %s ?;",
                     display_fields_str, search_method, search_method,
                     search_method);
        } else {
            snprintf(sql, sizeof(sql),
                     "SELECT id, common_name, scientific_name, description "
                     "FROM fish WHERE common_name %s ? OR scientific_name %s ? "
                     "OR description %s ?;",
                     search_method, search_method, search_method);
        }
    } else {
        /* String validation against whatever user provided, prints error */
        if (!is_family && !is_genus &&
            !librefish_db_field_is_valid(db, search_field)) {
            printty_debug("invalid field specified for search: %s\n",
                          search_field);
            return NULL;
        }

        const char *actual_column = search_field;
        const char *operator = search_method;

        if (is_family) {
            actual_column = "family_id";
            operator = "=";
            resolved_id = librefish_db_entity_find_id(
                db, librefish_db_entity_find("family"), keywords);
            if (resolved_id < 0) {
                printty_debug("no family found matching '%s'\n", keywords);
                return NULL;
            }
        } else if (is_genus) {
            actual_column = "genus_id";
            operator = "=";
            resolved_id = librefish_db_entity_find_id(
                db, librefish_db_entity_find("genus"), keywords);
            if (resolved_id < 0) {
                printty_debug("no genus found matching '%s'\n", keywords);
                return NULL;
            }
        }

        if (display_fields != NULL) {
            if (!csv_to_columns(db, display_fields, display_fields_str,
                                display_fields_size)) {
                return NULL;
            }

            snprintf(sql, sizeof(sql), "SELECT %s FROM fish WHERE %s %s ?;",
                     display_fields_str, actual_column, operator);
        } else {
            snprintf(sql, sizeof(sql), "SELECT %s FROM fish WHERE %s %s ?;",
                     actual_column, actual_column, operator);
        }
    }

    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return NULL;
    }

    if (is_family || is_genus) {
        sqlite3_bind_int64(stmt, 1, resolved_id);
    } else {
        sqlite3_bind_text(stmt, 1, pattern, -1, SQLITE_TRANSIENT);
    }

    if (search_field == NULL) {
        sqlite3_bind_text(stmt, 2, pattern, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, pattern, -1, SQLITE_TRANSIENT);
    }

    /* Create JSON array to hold results only, becomes nested array below */
    cJSON *root = NULL;
    root = cJSON_CreateArray();

    bool full_display = (search_field == NULL && display_fields == NULL);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON *row = NULL;
        row = cJSON_CreateObject();

        librefish_db_row_to_json(stmt, row, skip_null);
        substitute_names(db, row, skip_null);
        months_to_array(row);

        if (full_display) {
            cJSON *id_item = cJSON_GetObjectItem(row, "id");
            if (id_item != NULL) {
                add_relationships_to_json(db, row, id_item->valueint,
                                          skip_null);
            }
        }

        cJSON_AddItemToArray(root, row);
    }

    sqlite3_finalize(stmt);
    return root;
}

/*
 * ====================================================== Writing fish data
 *
 * Structure: files add.c, modify.c, import.c -> code driven by input.c
 *      input.c - collect everything from user ->
 *      librefish_db_begin() ->
 *      librefish_db_add_fish() / _update_fish() / _delete_fish() / etc ->
 *      insert_row() / update_row() ->
 *      write_relations() ->
 *          link_clear() / links_add (db_entity.c)
 *          clear_fish_geo_areas / add_geo_area ->
 *          images.c -> db_images.c ->
 *      librefish_db_commit() / librefish_db_rollback()
 */

bool librefish_db_add_fish(sqlite3 *db, resolved_field_t *fields,
                           int field_count)
{
    if (field_count < 1) {
        printty_debug("critical: no field count provided\n");
        return false;
    }

    return librefish_db_insert_row(db, "fish", fields, field_count, true);
}

bool librefish_db_update_fish(sqlite3 *db, resolved_field_t *fields,
                              int field_count, char null_columns[][128],
                              int null_count, int fish_id)
{
    return librefish_db_update_row(db, "fish", fields, field_count,
                                   null_columns, null_count, fish_id, true);
}

bool librefish_db_delete_fish(sqlite3 *db, int fish_id)
{
    if ((db == NULL) || (fish_id < 0)) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (int)fish_id\n");
        return false;
    }

    /* Geo areas, images and links go with it (ON DELETE CASCADE) */
    const char *sql = "DELETE FROM fish WHERE id = ?;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    sqlite3_bind_int64(stmt, 1, fish_id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        printty_debug("failed to delete fish (%i): %s\n", fish_id,
                      sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return false;
    }

    sqlite3_finalize(stmt);
    return true;
}

bool librefish_db_clear_fish_geo_areas(sqlite3 *db, int fish_id)
{
    if ((db == NULL) || (fish_id < 0)) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (int)fish_id\n");
        return false;
    }

    const char *sql = "DELETE FROM geo_areas WHERE fish_id = ?;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    sqlite3_bind_int64(stmt, 1, fish_id);

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        printty_debug("failed to clear geo-data entries for fish (%i): %s\n",
                      fish_id, sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return false;
    }

    sqlite3_finalize(stmt);
    return true;
}

bool librefish_db_add_geo_area(sqlite3 *db, int fish_id, const geo_area_t *geo)
{
    if ((db == NULL) || (geo == NULL)) {
        printty_debug(
            "invalid input parameter(s): (sqlite3)db | (geo_area_t)geo\n");
        return false;
    }

    sqlite3_stmt *stmt;
    const char *sql = "INSERT INTO geo_areas (latitude, longitude, "
                      "radius_meters, label, country, fish_id) "
                      "VALUES (?, ?, ?, ?, ?, ?);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) {
        printty_debug("failed to prepare SQL statement: %s\n",
                      sqlite3_errmsg(db));
        return false;
    }

    sqlite3_bind_int64(stmt, 6, fish_id);
    sqlite3_bind_double(stmt, 1, geo->latitude);
    sqlite3_bind_double(stmt, 2, geo->longitude);
    sqlite3_bind_double(stmt, 3, geo->radius_meters);

    if (geo->label[0] == '\0') {
        sqlite3_bind_null(stmt, 4);
    } else {
        sqlite3_bind_text(stmt, 4, geo->label, -1, SQLITE_TRANSIENT);
    }

    if (geo->country[0] == '\0') {
        sqlite3_bind_null(stmt, 5);
    } else {
        sqlite3_bind_text(stmt, 5, geo->country, -1, SQLITE_TRANSIENT);
    }

    if (sqlite3_step(stmt) != SQLITE_DONE) {
        printty_debug("failed to insert geo area: %s\n", sqlite3_errmsg(db));
        sqlite3_finalize(stmt);
        return false;
    }

    sqlite3_finalize(stmt);
    return true;
}

/*
 * ====================================================== Look-alike links
 */

cJSON *librefish_db_similar_names(sqlite3 *db, int fish_id)
{
    /* Fix applied to related species import bug - a link counts in
     * bidirectionally, the named fish species on both ends (the one it
     * named and the one that named it, so UNION drops duplicates for
     * when both fish name each other and generate the same entry in the
     * table.
     *
     * Implementation Notes for bug fix:
     * The 'IN' subquery keeps a fish row when its id is in the list that
     * subquery returns.
     * UNION joins two result lists and removes duplicates. */
    const char *sql =
        "SELECT f.scientific_name FROM fish f WHERE f.id IN ("
        "   SELECT similar_id FROM fish_similar WHERE fish_id = ?1"
        "   UNION"
        "   SELECT fish_id FROM fish_similar WHERE similar_id = ?1"
        ") ORDER BY f.scientific_name;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return NULL;

    sqlite3_bind_int64(stmt, 1, fish_id);

    /* We have to typecast our sqlite3_column_text to match what cJSON
     * expects, because sqlite3 column text is not a constant string */
    cJSON *names = cJSON_CreateArray();
    while (names != NULL && sqlite3_step(stmt) == SQLITE_ROW) {
        cJSON_AddItemToArray(
            names,
            cJSON_CreateString((const char *)sqlite3_column_text(stmt, 0)));
    }

    sqlite3_finalize(stmt);
    return names;
}

bool librefish_db_similar_clear(sqlite3 *db, int fish_id)
{
    /* Fixes bug by removing two-way (bidirectional) table linking and only
     * delete the fishs own rows, never rows for another fish entry that it
     * doesn't necessarily own even if it's a two-way reference. Rows where
     * another fish named this one belong to that other fish and stay. */
    const char *sql =
        "DELETE FROM fish_similar WHERE fish_id = ?1;";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, fish_id);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;

    sqlite3_finalize(stmt);
    return ok;
}

bool librefish_db_similar_add(sqlite3 *db, int fish_id, int similar_id)
{
    /* One row, owned by the fish that named the other one, the reverse
     * direction is no longer stored. librefish_db_similar_names() reads
     * both columns so each fish still shows the other. This fixes a bug
     * during import where importing fish data that contains a similar
     * species entry for a species which had not yet been imported gets
     * cleared and overwritten later when that actual species gets
     * imported if it has it's own (different) similar species list. */
    const char *sql = "INSERT OR IGNORE INTO fish_similar (fish_id, "
                      "similar_id) VALUES (?1, ?2);";
    printty_debug("SQL statement to issue (pre-processing): %s\n", sql);

    sqlite3_stmt *stmt = NULL;
    if (sqlite3_prepare_v2(db, sql, -1, &stmt, NULL) != SQLITE_OK) return false;

    sqlite3_bind_int64(stmt, 1, fish_id);
    sqlite3_bind_int64(stmt, 2, similar_id);

    bool ok = sqlite3_step(stmt) == SQLITE_DONE;
    if (!ok)
        printty_debug("failed to link similar species: %s\n",
                      sqlite3_errmsg(db));

    sqlite3_finalize(stmt);
    return ok;
}
