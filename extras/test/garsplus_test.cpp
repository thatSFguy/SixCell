/**
 * GARSplus host test program.
 *
 * Builds against src/ with a desktop compiler; see the Makefile next to it.
 * Exits with status 0 when every check passes.
 */
#include "GARSplus.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
static long checks = 0;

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

static const double PI_ = 3.14159265358979323846;

/* Deterministic pseudo-random numbers (xorshift64), same on every platform */
static unsigned long long rng_state = 0x9E3779B97F4A7C15ULL;
static double rand_unit(void) {
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (double)(rng_state >> 11) / 9007199254740992.0; /* [0, 1) */
}
static double rand_range(double lo, double hi) { return lo + (hi - lo) * rand_unit(); }

/* Random point, uniform over the sphere */
static void rand_point(double *lat, double *lon) {
    *lat = asin(rand_range(-1.0, 1.0)) * 180.0 / PI_;
    *lon = rand_range(-180.0, 180.0);
}

/* Great-circle distance in meters */
static double dist_m(double lat1, double lon1, double lat2, double lon2) {
    double r = PI_ / 180.0;
    double dlat = (lat2 - lat1) * r, dlon = (lon2 - lon1) * r;
    double a = sin(dlat / 2) * sin(dlat / 2) +
               cos(lat1 * r) * cos(lat2 * r) * sin(dlon / 2) * sin(dlon / 2);
    return 2.0 * 6371000.0 * asin(sqrt(a < 1.0 ? a : 1.0));
}

static garsplus_id_t enc(double lat, double lon, int level) {
    garsplus_id_t id = 0;
    garsplus_err_t err = garsplus_encode(lat, lon, level, &id);
    CHECK(err == GARSPLUS_OK, "encode(%.9f, %.9f, %d) -> %d", lat, lon, level, err);
    return id;
}

/* --- Known IDs (must not change between versions) --- */
static void test_known_vectors(void) {
    struct { double lat, lon; int level; const char *text; } v[] = {
        {43.12345, 83.12345, 22, "7NRYJQZPF4"},
        {43.12345, 83.12345, 17, "7NRYJQZM"},
        {43.12345, 83.12345, 13, "7NRYJQ"},
        {43.12345, 83.12345, 30, "7NRYJQZPF4Z76"},
        {-33.8568, 151.2153, 22, "EHH7T0M74C"},
        {0.0, 0.0, 0, "2"},
        {90.0, 0.0, 1, "BG"},
    };
    for (unsigned k = 0; k < sizeof(v) / sizeof(v[0]); k++) {
        char text[GARSPLUS_TEXT_SIZE];
        garsplus_id_t id = enc(v[k].lat, v[k].lon, v[k].level);
        CHECK(garsplus_to_text(id, text, sizeof text) == GARSPLUS_OK, "to_text");
        CHECK(strcmp(text, v[k].text) == 0, "(%g, %g, %d): got %s, want %s",
              v[k].lat, v[k].lon, v[k].level, text, v[k].text);
    }
}

/* --- Faces: the six axis directions land on the six faces --- */
static void test_faces(void) {
    struct { double lat, lon; int face; } f[] = {
        {0, 0, 0}, {0, 90, 1}, {90, 0, 2}, {0, 180, 3}, {0, -90, 4}, {-90, 0, 5},
    };
    for (unsigned k = 0; k < 6; k++) {
        garsplus_id_t id = enc(f[k].lat * 0.99 + 0.1, f[k].lon * 0.99 + 0.1, 0);
        CHECK((int)(id >> 61) == f[k].face, "(%g, %g) face %d, want %d",
              f[k].lat, f[k].lon, (int)(id >> 61), f[k].face);
        CHECK(garsplus_level(id) == 0, "level %d", garsplus_level(id));
    }
    /* -180 and 180 are the same meridian */
    CHECK(enc(10.0, 180.0, 30) == enc(10.0, -180.0, 30), "lon +-180 differ");
}

/* --- Round trip, nesting and the compact forms at random points --- */
static void test_random_points(void) {
    for (int n = 0; n < 300000; n++) {
        double lat, lon;
        rand_point(&lat, &lon);
        int level = n % (GARSPLUS_MAX_LEVEL + 1);
        garsplus_id_t id = enc(lat, lon, level);
        CHECK(garsplus_level(id) == level, "level %d, want %d", garsplus_level(id), level);

        /* The center encodes to the same cell and lies near the point */
        garsplus_point_t c;
        CHECK(garsplus_center(id, &c) == GARSPLUS_OK, "center");
        CHECK(enc(c.lat, c.lon, level) == id, "center of level %d cell moves", level);
        double size = garsplus_cell_size_m(level);
        CHECK(dist_m(lat, lon, c.lat, c.lon) <= size, "point %.0f m from center, size %.0f",
              dist_m(lat, lon, c.lat, c.lon), size);

        /* Corners are about a half diagonal from the center */
        garsplus_point_t corner[4];
        CHECK(garsplus_corners(id, corner) == GARSPLUS_OK, "corners");
        for (int k = 0; k < 4; k++) {
            double d = dist_m(c.lat, c.lon, corner[k].lat, corner[k].lon);
            CHECK(d > 0.4 * size && d < 1.1 * size, "corner %d at %.3g m, size %.3g", k, d, size);
        }

        /* Nesting: the parent at every coarser level is that level's cell */
        int coarser = (int)(rand_unit() * (level + 1));
        garsplus_id_t parent;
        CHECK(garsplus_parent(id, coarser, &parent) == GARSPLUS_OK, "parent");
        CHECK(parent == enc(lat, lon, coarser), "parent at %d of level %d differs", coarser, level);
        if (level < GARSPLUS_MAX_LEVEL) {
            /* All IDs inside a cell lie strictly between id - m and id + m */
            garsplus_id_t child = enc(lat, lon, GARSPLUS_MAX_LEVEL);
            garsplus_id_t m = id & (~id + 1);
            CHECK(child > id - m && child < id + m, "level 30 cell outside parent range");
        }

        /* Compact forms */
        uint8_t bytes[GARSPLUS_MAX_BYTES];
        int len = 0;
        garsplus_id_t back = 0;
        CHECK(garsplus_to_bytes(id, bytes, sizeof bytes, &len) == GARSPLUS_OK, "to_bytes");
        CHECK(len == (2 * level + 4 + 7) / 8, "bytes %d at level %d", len, level);
        CHECK(garsplus_from_bytes(bytes, len, &back) == GARSPLUS_OK && back == id, "bytes round trip");

        char text[GARSPLUS_TEXT_SIZE];
        CHECK(garsplus_to_text(id, text, sizeof text) == GARSPLUS_OK, "to_text");
        CHECK((int)strlen(text) == (2 * level + 4 + 4) / 5, "text %s at level %d", text, level);
        CHECK(garsplus_from_text(text, &back) == GARSPLUS_OK && back == id, "text round trip %s", text);
    }
}

/* --- Cell sizes stay within the documented spread --- */
static void test_cell_sizes(void) {
    const int level = 16;
    double lo = 1e30, hi = 0;
    for (int n = 0; n < 20000; n++) {
        double lat, lon;
        rand_point(&lat, &lon);
        garsplus_point_t c[4];
        garsplus_corners(enc(lat, lon, level), c);
        /* Area of the quadrilateral from its two triangles' sides (flat at this size) */
        double a = dist_m(c[0].lat, c[0].lon, c[1].lat, c[1].lon);
        double b = dist_m(c[1].lat, c[1].lon, c[2].lat, c[2].lon);
        double d = dist_m(c[2].lat, c[2].lon, c[3].lat, c[3].lon);
        double e = dist_m(c[3].lat, c[3].lon, c[0].lat, c[0].lon);
        double g = dist_m(c[0].lat, c[0].lon, c[2].lat, c[2].lon);
        double s1 = (a + b + g) / 2, s2 = (d + e + g) / 2;
        double area = sqrt(s1 * (s1 - a) * (s1 - b) * (s1 - g)) +
                      sqrt(s2 * (s2 - d) * (s2 - e) * (s2 - g));
        if (area < lo) lo = area;
        if (area > hi) hi = area;
        double longest = fmax(fmax(a, b), fmax(d, e)), shortest = fmin(fmin(a, b), fmin(d, e));
        CHECK(longest / shortest < 1.5, "edges %.1f / %.1f", longest, shortest);
    }
    CHECK(hi / lo < 1.45, "area spread %.3f", hi / lo);
    double avg = garsplus_cell_size_m(level);
    CHECK(sqrt(lo) < avg && sqrt(hi) > avg, "average %.1f outside [%.1f, %.1f]", avg, sqrt(lo), sqrt(hi));
}

/* --- Neighbors --- */
static void check_neighbors(garsplus_id_t id, int offset, int want) {
    garsplus_id_t out[25];
    int count = -1;
    CHECK(garsplus_neighbors(id, offset, out, 25, &count) == GARSPLUS_OK, "neighbors");
    CHECK(count == want, "%d neighbors, want %d", count, want);

    int level = garsplus_level(id);
    double size = garsplus_cell_size_m(level);
    garsplus_point_t c, p, cc[4], nc[4];
    garsplus_center(id, &c);
    garsplus_corners(id, cc);
    int has_center = 0, edge_neighbors = 0;
    for (int i = 0; i < count; i++) {
        if (out[i] == id) has_center = 1;
        /* A neighbor sharing two corners shares an edge */
        garsplus_corners(out[i], nc);
        int shared = 0;
        for (int a = 0; a < 4; a++)
            for (int b = 0; b < 4; b++)
                if (dist_m(cc[a].lat, cc[a].lon, nc[b].lat, nc[b].lon) < 1e-3 * size) shared++;
        if (out[i] != id && shared == 2) edge_neighbors++;
        CHECK(garsplus_level(out[i]) == level, "neighbor level %d", garsplus_level(out[i]));
        for (int j = i + 1; j < count; j++)
            CHECK(out[i] != out[j], "duplicate neighbor");
        garsplus_center(out[i], &p);
        double d = dist_m(c.lat, c.lon, p.lat, p.lon);
        CHECK(d < (offset * 1.414 + 0.2) * 1.25 * size, "neighbor %.3g m away, size %.3g", d, size);
    }
    CHECK(has_center, "center missing");
    CHECK(edge_neighbors == 4, "%d neighbors share an edge, want 4", edge_neighbors);
}

static void test_neighbors(void) {
    /* Random cells, mostly well inside a face */
    for (int n = 0; n < 50000; n++) {
        double lat, lon;
        rand_point(&lat, &lon);
        int level = 3 + n % (GARSPLUS_MAX_LEVEL - 2);
        int offset = (n % 3 == 0) ? 2 : 1;
        garsplus_id_t id = enc(lat, lon, level);
        /* Skip cells within reach of a cube corner, where fewer cells exist */
        garsplus_point_t c;
        garsplus_center(id, &c);
        double corner_lat = asin(1.0 / sqrt(3.0)) * 180.0 / PI_;
        int near_corner = 0;
        for (int k = 0; k < 8; k++) {
            double clat = (k & 4) ? -corner_lat : corner_lat;
            double clon = -135.0 + 90.0 * (k & 3);
            if (dist_m(c.lat, c.lon, clat, clon) < 4.0 * offset * garsplus_cell_size_m(level))
                near_corner = 1;
        }
        if (!near_corner)
            check_neighbors(id, offset, (2 * offset + 1) * (2 * offset + 1));
    }

    /* Across face edges: the equator at lon 45 and the 45th meridian band */
    check_neighbors(enc(0.0, 45.0, 20), 1, 9);
    check_neighbors(enc(0.0, 44.99999, 20), 2, 25);
    check_neighbors(enc(45.0, 0.0, 18), 1, 9);
    check_neighbors(enc(-45.0, 180.0, 18), 1, 9);
    check_neighbors(enc(10.0, 180.0, 22), 1, 9);

    /* At a cube corner three faces meet: 3 cells around it on each side */
    double corner_lat = asin(1.0 / sqrt(3.0)) * 180.0 / PI_;
    garsplus_id_t corner = enc(corner_lat + 1e-7, 45.0 + 1e-7, 20);
    check_neighbors(corner, 1, 8);
    garsplus_id_t out[25];
    int count;

    /* Errors and limits */
    garsplus_id_t id = enc(43.12345, 83.12345, 20);
    CHECK(garsplus_neighbors(id, 1, out, 4, &count) == GARSPLUS_ERR_BUFFER_OVERFLOW, "overflow");
    CHECK(count == 4, "overflow count %d", count);
    CHECK(garsplus_neighbors(id, 0, out, 1, &count) == GARSPLUS_OK && count == 1 && out[0] == id, "offset 0");
    CHECK(garsplus_neighbors(id, -1, out, 25, &count) == GARSPLUS_ERR_INVALID_ID, "offset -1");
    CHECK(garsplus_neighbors(enc(1, 1, 1), 2, out, 25, &count) == GARSPLUS_ERR_INVALID_ID, "offset >= 2^level");
    CHECK(garsplus_neighbors(0, 1, out, 25, &count) == GARSPLUS_ERR_INVALID_ID, "invalid id");
}

/* --- Input validation --- */
static void test_rejects(void) {
    garsplus_id_t id;
    double nan = sqrt(-1.0);
    CHECK(garsplus_encode(90.001, 0, 10, &id) == GARSPLUS_ERR_LAT_RANGE, "lat 90.001");
    CHECK(garsplus_encode(nan, 0, 10, &id) == GARSPLUS_ERR_LAT_RANGE, "lat NaN");
    CHECK(garsplus_encode(0, -180.001, 10, &id) == GARSPLUS_ERR_LON_RANGE, "lon -180.001");
    CHECK(garsplus_encode(0, nan, 10, &id) == GARSPLUS_ERR_LON_RANGE, "lon NaN");
    CHECK(garsplus_encode(0, 0, -1, &id) == GARSPLUS_ERR_LEVEL_RANGE, "level -1");
    CHECK(garsplus_encode(0, 0, 31, &id) == GARSPLUS_ERR_LEVEL_RANGE, "level 31");
    CHECK(garsplus_encode(0, 0, 10, NULL) == GARSPLUS_ERR_BUFFER_OVERFLOW, "NULL id");

    /* Invalid IDs: no marker, face 6 or 7, marker at an odd bit, no marker under face bits */
    garsplus_id_t bad[] = { 0, ((garsplus_id_t)6 << 61) | 1, ((garsplus_id_t)7 << 61) | 1,
                            ((garsplus_id_t)1 << 61) | 2, (garsplus_id_t)1 << 62 };
    garsplus_point_t p;
    for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        CHECK(garsplus_level(bad[k]) == -1, "level of bad id %u", k);
        CHECK(garsplus_center(bad[k], &p) == GARSPLUS_ERR_INVALID_ID, "center of bad id %u", k);
    }

    id = enc(43.12345, 83.12345, 20);
    garsplus_id_t parent;
    CHECK(garsplus_parent(id, 21, &parent) == GARSPLUS_ERR_LEVEL_RANGE, "finer parent");
    CHECK(garsplus_parent(id, 20, &parent) == GARSPLUS_OK && parent == id, "same-level parent");

    /* Bytes: wrong length or a missing marker */
    uint8_t b[GARSPLUS_MAX_BYTES];
    int len;
    garsplus_to_bytes(id, b, sizeof b, &len);
    CHECK(garsplus_to_bytes(id, b, len - 1, &len) == GARSPLUS_ERR_BUFFER_OVERFLOW, "small byte buffer");
    garsplus_to_bytes(id, b, sizeof b, &len);
    garsplus_id_t back;
    /* Dropping bytes can leave a valid coarser cell, but never this one */
    CHECK(garsplus_from_bytes(b, len - 1, &back) != GARSPLUS_OK || back != id, "short bytes");
    b[len] = 0;
    CHECK(garsplus_from_bytes(b, len + 1, &back) == GARSPLUS_ERR_INVALID_ID, "padded bytes");
    CHECK(garsplus_from_bytes(b, 0, &back) == GARSPLUS_ERR_INVALID_ID, "no bytes");

    /* Text */
    char text[GARSPLUS_TEXT_SIZE];
    garsplus_to_text(id, text, sizeof text);
    CHECK(garsplus_to_text(id, text, (int)strlen(text)) == GARSPLUS_ERR_BUFFER_OVERFLOW, "small text buffer");
    for (char *c = text; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
    CHECK(garsplus_from_text(text, &back) == GARSPLUS_OK && back == id, "lowercase");
    const char *bad_text[] = {
        "",
        "7NRYJQZPF40",    /* level 22 ID with a character too many */
        "7NRYJQZPFI", "7NRYJQZPFL", "7NRYJQZPFO", "7NRYJQZPFU", "7NRYJQZPF-",
        "Z0",             /* face 7 */
        "7NRYJQZPF4Z77",  /* sets the padding bit past the end of a level 30 ID */
        "7NRYJQZPF4Z760", /* 14 characters */
    };
    for (unsigned k = 0; k < sizeof(bad_text) / sizeof(bad_text[0]); k++)
        CHECK(garsplus_from_text(bad_text[k], &back) == GARSPLUS_ERR_INVALID_ID, "accepted \"%s\"", bad_text[k]);
}

/* --- The documented size claims --- */
static void test_form_sizes(void) {
    for (int level = 0; level <= GARSPLUS_MAX_LEVEL; level++) {
        int with_marker = (2 * level + 4 + 7) / 8, without = (2 * level + 3 + 7) / 8;
        CHECK(with_marker == without, "level %d: marker costs a byte", level);
        int t_with = (2 * level + 4 + 4) / 5, t_without = (2 * level + 3 + 4) / 5;
        int listed = (level % 5 == 1);
        CHECK((t_with != t_without) == listed, "level %d: text claim", level);
    }
}

int main(void) {
    test_known_vectors();
    test_faces();
    test_random_points();
    test_cell_sizes();
    test_neighbors();
    test_rejects();
    test_form_sizes();

    printf("%ld checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}
