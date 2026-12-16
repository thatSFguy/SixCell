/**
 * GARSplus host test program.
 *
 * Builds against src/ with a desktop compiler; see the Makefile next to it.
 * Exits with status 0 when every check passes.
 */
#include "GARSplus.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...)                                              \
    do {                                                              \
        checks++;                                                     \
        if (!(cond)) {                                                \
            failures++;                                               \
            if (failures <= 20) {                                     \
                printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond); \
                printf(__VA_ARGS__);                                  \
                printf("\n");                                         \
            }                                                         \
        }                                                             \
    } while (0)

static const int RESOLUTIONS[] = {2, 3, 7, 50, 100, 333, 500, 1000};
static const int NUM_RES = sizeof(RESOLUTIONS) / sizeof(RESOLUTIONS[0]);

/* Deterministic pseudo-random numbers (xorshift64), same on every platform */
static unsigned long long rng_state = 0x9E3779B97F4A7C15ULL;
static double rand_unit(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (double)(rng_state >> 11) / 9007199254740992.0; /* [0, 1) */
}
static double rand_range(double lo, double hi) {
    return lo + (hi - lo) * rand_unit();
}

/* Tolerance for "point lies in cell" checks: decode recomputes edges */
static const double EPS = 1e-9;

static void encode_ok(double lat, double lon, int res, char id[GARSPLUS_ID_SIZE]) {
    garsplus_err_t err = garsplus_encode(lat, lon, res, id, GARSPLUS_ID_SIZE);
    CHECK(err == GARSPLUS_OK, "encode(%.9f, %.9f, %d) -> %d", lat, lon, res, err);
}

/* --- Known IDs (must not change between versions) --- */
static void test_known_vectors(void) {
    struct { double lat, lon; int res; const char *id; } v[] = {
        {43.12345, 83.12345, 3,   "0003AEVNWN07118302"},
        {43.12345, 83.12345, 50,  "0050AAGYJX00427100"},
        {43.12345, 83.12345, 500, "0500AAASRG00042712"},
    };
    for (unsigned i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
        char id[GARSPLUS_ID_SIZE];
        encode_ok(v[i].lat, v[i].lon, v[i].res, id);
        CHECK(strcmp(id, v[i].id) == 0, "got %s, want %s", id, v[i].id);
        CHECK(strlen(id) == GARSPLUS_ID_LEN, "length %u", (unsigned)strlen(id));
    }
}

/* --- Round trip: every ID decodes, contains its point, and is stable --- */
static void test_round_trip(void) {
    for (int n = 0; n < 300000; n++) {
        int res = RESOLUTIONS[n % NUM_RES];
        double lat = rand_range(-89.99, 89.99);
        double lon = rand_range(-180.0, 180.0);

        char id[GARSPLUS_ID_SIZE];
        encode_ok(lat, lon, res, id);
        CHECK(strlen(id) == GARSPLUS_ID_LEN, "%s", id);

        garsplus_bbox_t b;
        garsplus_err_t err = garsplus_decode(id, &b);
        CHECK(err == GARSPLUS_OK, "decode(%s) -> %d", id, err);
        if (err != GARSPLUS_OK) continue;

        CHECK(b.resolution == res, "%s resolution %d", id, b.resolution);
        CHECK(lat >= b.lat_south - EPS && lat <= b.lat_north + EPS,
              "%s lat %.9f not in [%.9f, %.9f]", id, lat, b.lat_south, b.lat_north);
        CHECK(lon >= b.lon_west - EPS && lon <= b.lon_east + EPS,
              "%s lon %.9f not in [%.9f, %.9f]", id, lon, b.lon_west, b.lon_east);

        char again[GARSPLUS_ID_SIZE];
        double clat = (b.lat_south + b.lat_north) / 2.0;
        double clon = (b.lon_west + b.lon_east) / 2.0;
        if (clon > 180.0) clon = 180.0; /* last cell in a row overhangs 180 */
        encode_ok(clat, clon, res, again);
        CHECK(strcmp(id, again) == 0, "center of %s encodes to %s", id, again);
    }
}

/* --- Neighbors --- */

/* Checks that ids[] form a complete (2*offset+1)^2 block around center_id:
 * rows touch with no gaps, cells in a row touch, and the middle cell of each
 * row overlaps the center cell in longitude. */
static void check_block(const char *center_id, int offset,
                        char ids[][GARSPLUS_ID_SIZE], int count) {
    int side = 2 * offset + 1;
    CHECK(count == side * side, "%s: %d neighbors, want %d", center_id, count, side * side);
    if (count != side * side) return;

    garsplus_bbox_t c;
    garsplus_decode(center_id, &c);

    int has_center = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(ids[i], center_id) == 0) has_center = 1;
        for (int j = i + 1; j < count; j++)
            CHECK(strcmp(ids[i], ids[j]) != 0, "%s: duplicate %s", center_id, ids[i]);
    }
    CHECK(has_center, "%s: center missing", center_id);
    CHECK(strcmp(ids[offset * side + offset], center_id) == 0,
          "%s: center not in the middle (%s)", center_id, ids[offset * side + offset]);

    garsplus_bbox_t prev_row;
    for (int r = 0; r < side; r++) {
        garsplus_bbox_t row[64];
        for (int k = 0; k < side; k++) {
            garsplus_err_t err = garsplus_decode(ids[r * side + k], &row[k]);
            CHECK(err == GARSPLUS_OK, "%s: neighbor %s -> %d", center_id, ids[r * side + k], err);
        }
        for (int k = 1; k < side; k++) {
            CHECK(fabs(row[k].lat_south - row[0].lat_south) < EPS,
                  "%s: row %d not one band", center_id, r);
            CHECK(fabs(row[k].lon_west - row[k - 1].lon_east) < EPS,
                  "%s: gap in row %d between %s and %s", center_id, r,
                  ids[r * side + k - 1], ids[r * side + k]);
        }
        if (r > 0)
            CHECK(fabs(row[0].lat_south - prev_row.lat_north) < EPS,
                  "%s: gap between rows %d and %d", center_id, r - 1, r);
        garsplus_bbox_t mid = row[offset];
        CHECK(mid.lon_west < c.lon_east && mid.lon_east > c.lon_west,
              "%s: row %d middle %s does not overlap center", center_id, r,
              ids[r * side + offset]);
        prev_row = row[0];
    }
}

static void test_neighbors_random(void) {
    for (int n = 0; n < 50000; n++) {
        int res = RESOLUTIONS[n % NUM_RES];
        double lat = rand_range(-85.0, 85.0);
        double lon = rand_range(-175.0, 175.0);
        int offset = (n % 3 == 0) ? 2 : 1;

        char id[GARSPLUS_ID_SIZE];
        encode_ok(lat, lon, res, id);

        char ids[25][GARSPLUS_ID_SIZE];
        int count = -1;
        garsplus_err_t err = garsplus_neighbors(id, offset, ids, 25, &count);
        CHECK(err == GARSPLUS_OK, "neighbors(%s) -> %d", id, err);
        if (err == GARSPLUS_OK) check_block(id, offset, ids, count);
    }
}

static void test_neighbors_equator(void) {
    for (int i = 0; i < NUM_RES; i++) {
        int res = RESOLUTIONS[i];
        double small = 0.0009 * res / 100.0 / 10.0; /* a tenth of a band */
        double lats[] = {small, -small, 0.0};
        for (int j = 0; j < 3; j++) {
            char id[GARSPLUS_ID_SIZE];
            encode_ok(lats[j], 10.0, res, id);
            char ids[9][GARSPLUS_ID_SIZE];
            int count = -1;
            garsplus_err_t err = garsplus_neighbors(id, 1, ids, 9, &count);
            CHECK(err == GARSPLUS_OK, "neighbors(%s) -> %d", id, err);
            check_block(id, 1, ids, count);
        }
    }
}

static void test_neighbors_edges(void) {
    char id[GARSPLUS_ID_SIZE], ids[25][GARSPLUS_ID_SIZE];
    int count;

    /* Antimeridian, east side: the east column is left out, the center is not */
    encode_ok(43.12345, 179.9999, 100, id);
    CHECK(garsplus_neighbors(id, 1, ids, 9, &count) == GARSPLUS_OK, "%s", id);
    CHECK(count == 6, "east edge: %d neighbors, want 6", count);
    int has_center = 0;
    for (int i = 0; i < count; i++) if (strcmp(ids[i], id) == 0) has_center = 1;
    CHECK(has_center, "east edge: center %s missing", id);

    /* Antimeridian, west side */
    encode_ok(-43.12345, -179.9999, 100, id);
    CHECK(garsplus_neighbors(id, 1, ids, 9, &count) == GARSPLUS_OK, "%s", id);
    CHECK(count == 6, "west edge: %d neighbors, want 6", count);

    /* Near the pole: the row past the pole is left out */
    encode_ok(89.9999, 0.0, 100, id);
    CHECK(garsplus_neighbors(id, 1, ids, 9, &count) == GARSPLUS_OK, "%s", id);
    CHECK(count == 6, "pole: %d neighbors, want 6", count);

    /* Too small an array reports how many were written */
    encode_ok(43.12345, 83.12345, 50, id);
    CHECK(garsplus_neighbors(id, 1, ids, 4, &count) == GARSPLUS_ERR_BUFFER_OVERFLOW, "overflow");
    CHECK(count == 4, "overflow count %d, want 4", count);

    /* offset 0 is the cell itself */
    CHECK(garsplus_neighbors(id, 0, ids, 1, &count) == GARSPLUS_OK, "offset 0");
    CHECK(count == 1 && strcmp(ids[0], id) == 0, "offset 0: %d %s", count, ids[0]);

    CHECK(garsplus_neighbors(id, -1, ids, 9, &count) == GARSPLUS_ERR_INVALID_ID, "offset -1");
    CHECK(garsplus_neighbors("bogus", 1, ids, 9, &count) == GARSPLUS_ERR_INVALID_ID, "bad id");
}

/* --- Input validation --- */
static void test_encode_rejects(void) {
    char id[GARSPLUS_ID_SIZE];
    double nan = sqrt(-1.0);
    CHECK(garsplus_encode(90.0, 0, 100, id, sizeof id) == GARSPLUS_ERR_LAT_RANGE, "lat 90");
    CHECK(garsplus_encode(-90.0, 0, 100, id, sizeof id) == GARSPLUS_ERR_LAT_RANGE, "lat -90");
    CHECK(garsplus_encode(nan, 0, 100, id, sizeof id) == GARSPLUS_ERR_LAT_RANGE, "lat NaN");
    CHECK(garsplus_encode(0, 180.001, 100, id, sizeof id) == GARSPLUS_ERR_LON_RANGE, "lon 180.001");
    CHECK(garsplus_encode(0, nan, 100, id, sizeof id) == GARSPLUS_ERR_LON_RANGE, "lon NaN");
    CHECK(garsplus_encode(0, 0, 1, id, sizeof id) == GARSPLUS_ERR_RES_RANGE, "res 1");
    CHECK(garsplus_encode(0, 0, 1001, id, sizeof id) == GARSPLUS_ERR_RES_RANGE, "res 1001");
    CHECK(garsplus_encode(0, 0, 100, id, GARSPLUS_ID_SIZE - 1) == GARSPLUS_ERR_BUFFER_OVERFLOW, "small buffer");
    CHECK(garsplus_encode(0, 0, 100, NULL, GARSPLUS_ID_SIZE) == GARSPLUS_ERR_BUFFER_OVERFLOW, "NULL buffer");

    /* Both ends of the longitude range encode and decode */
    garsplus_bbox_t b;
    CHECK(garsplus_encode(10, 180.0, 100, id, sizeof id) == GARSPLUS_OK, "lon 180");
    CHECK(garsplus_decode(id, &b) == GARSPLUS_OK, "decode lon 180 cell %s", id);
    CHECK(garsplus_encode(10, -180.0, 100, id, sizeof id) == GARSPLUS_OK, "lon -180");
    CHECK(garsplus_decode(id, &b) == GARSPLUS_OK, "decode lon -180 cell %s", id);
}

static void test_decode_rejects(void) {
    garsplus_bbox_t b;
    const char *bad[] = {
        "",
        "0050AAGYJX0042710",     /* 17 chars (truncated ID from 1.0.0) */
        "0050AAGYJX004271000",   /* 19 chars */
        "+050AAGYJX00427100",    /* sign in resolution */
        " 050AAGYJX00427100",    /* space in resolution */
        "0001AAGYJX00427100",    /* resolution below minimum */
        "1001AAGYJX00427100",    /* resolution above maximum */
        "0050CAGYJX00427100",    /* bad hemisphere */
        "0050AaGYJX00427100",    /* lowercase */
        "0050AIGYJX00427100",    /* I is not in the alphabet */
        "0050AAGYJX0042710X",    /* non-digit longitude */
        "0050AZZZZZ00000000",    /* latitude band past the pole */
        "0050AAGYJX99999999",    /* longitude index past 180 */
    };
    for (unsigned i = 0; i < sizeof(bad) / sizeof(bad[0]); i++)
        CHECK(garsplus_decode(bad[i], &b) == GARSPLUS_ERR_INVALID_ID, "accepted \"%s\"", bad[i]);
    CHECK(garsplus_decode(NULL, &b) == GARSPLUS_ERR_INVALID_ID, "NULL id");
    CHECK(garsplus_decode("0050AAGYJX00427100", NULL) == GARSPLUS_ERR_INVALID_ID, "NULL bbox");

    /* The highest bands and indices the encoder makes still decode */
    for (int i = 0; i < NUM_RES; i++) {
        char id[GARSPLUS_ID_SIZE];
        encode_ok(89.9999999, 180.0, RESOLUTIONS[i], id);
        CHECK(garsplus_decode(id, &b) == GARSPLUS_OK, "top-right cell %s rejected", id);
        encode_ok(-89.9999999, 180.0, RESOLUTIONS[i], id);
        CHECK(garsplus_decode(id, &b) == GARSPLUS_OK, "bottom-right cell %s rejected", id);
    }
}

int main(void) {
    test_known_vectors();
    test_round_trip();
    test_neighbors_random();
    test_neighbors_equator();
    test_neighbors_edges();
    test_encode_rejects();
    test_decode_rejects();

    printf("%d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
