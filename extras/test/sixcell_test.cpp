/**
 * SixCell host test program.
 *
 * Builds against src/ with a desktop compiler; see the Makefile next to it.
 * Given a file written by s2_reference.py, it also checks every line of it
 * against the library (`make s2check`).
 * Exits with status 0 when every check passes.
 */
#include "SixCell.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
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

static sixcell_id_t enc(double lat, double lon, int level) {
    sixcell_id_t id = 0;
    sixcell_err_t err = sixcell_encode(lat, lon, level, &id);
    CHECK(err == SIXCELL_OK, "encode(%.9f, %.9f, %d) -> %d", lat, lon, level, err);
    return id;
}

/* --- Known IDs, from Google's S2 library (must not change between versions) --- */
static void test_known_vectors(void) {
    struct { double lat, lon; int level; const char *text; sixcell_id_t s2; } v[] = {
        {43.12345, 83.12345, 22, "71RH3NB72C", 0x387111d567130000ULL},
        {43.12345, 83.12345, 17, "71RH3NB4", 0x387111d564000000ULL},
        {43.12345, 83.12345, 13, "71RH3N", 0x387111d400000000ULL},
        {43.12345, 83.12345, 30, "71RH3NB7287VY", 0x387111d567120fbfULL},
        {-33.8568, 151.2153, 22, "DC9AWSMGEC", 0x6b12ae6690730000ULL},
        {0.0, 0.0, 0, "2", 0x1000000000000000ULL},
        {90.0, 0.0, 1, "AG", 0x5400000000000000ULL},
        {37.8199, -122.4783, 20, "G22RD434J", 0x8085869064900000ULL},
    };
    for (unsigned k = 0; k < sizeof(v) / sizeof(v[0]); k++) {
        char text[SIXCELL_TEXT_SIZE];
        sixcell_id_t id = enc(v[k].lat, v[k].lon, v[k].level);
        CHECK(id == v[k].s2, "(%g, %g, %d): got %016llx, S2 has %016llx", v[k].lat, v[k].lon,
              v[k].level, (unsigned long long)id, (unsigned long long)v[k].s2);
        CHECK(sixcell_to_text(id, text, sizeof text) == SIXCELL_OK, "to_text");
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
        sixcell_id_t id = enc(f[k].lat * 0.99 + 0.1, f[k].lon * 0.99 + 0.1, 0);
        CHECK((int)(id >> 61) == f[k].face, "(%g, %g) face %d, want %d",
              f[k].lat, f[k].lon, (int)(id >> 61), f[k].face);
        CHECK(sixcell_level(id) == 0, "level %d", sixcell_level(id));
    }
    /* As in S2, -180 and 180 lie on a cell edge and give the cells either side */
    CHECK(enc(10.0, 180.0, 1) != enc(10.0, -180.0, 1), "lon +-180 same cell");
}

/* --- Round trip, nesting and the compact forms at random points --- */
static void test_random_points(void) {
    for (int n = 0; n < 300000; n++) {
        double lat, lon;
        rand_point(&lat, &lon);
        int level = n % (SIXCELL_MAX_LEVEL + 1);
        sixcell_id_t id = enc(lat, lon, level);
        CHECK(sixcell_level(id) == level, "level %d, want %d", sixcell_level(id), level);

        /* The center encodes to the same cell and lies near the point */
        sixcell_point_t c;
        CHECK(sixcell_center(id, &c) == SIXCELL_OK, "center");
        CHECK(enc(c.lat, c.lon, level) == id, "center of level %d cell moves", level);
        double size = sixcell_cell_size_m(level);
        CHECK(dist_m(lat, lon, c.lat, c.lon) <= size, "point %.0f m from center, size %.0f",
              dist_m(lat, lon, c.lat, c.lon), size);

        /* Corners are about a half diagonal from the center */
        sixcell_point_t corner[4];
        CHECK(sixcell_corners(id, corner) == SIXCELL_OK, "corners");
        for (int k = 0; k < 4; k++) {
            double d = dist_m(c.lat, c.lon, corner[k].lat, corner[k].lon);
            CHECK(d > 0.4 * size && d < 1.1 * size, "corner %d at %.3g m, size %.3g", k, d, size);
        }

        /* Nesting: the parent at every coarser level is that level's cell */
        int coarser = (int)(rand_unit() * (level + 1));
        sixcell_id_t parent;
        CHECK(sixcell_parent(id, coarser, &parent) == SIXCELL_OK, "parent");
        CHECK(parent == enc(lat, lon, coarser), "parent at %d of level %d differs", coarser, level);
        if (level < SIXCELL_MAX_LEVEL) {
            /* All IDs inside a cell lie strictly between id - m and id + m */
            sixcell_id_t child = enc(lat, lon, SIXCELL_MAX_LEVEL);
            sixcell_id_t m = id & (~id + 1);
            CHECK(child > id - m && child < id + m, "level 30 cell outside parent range");
        }

        /* Compact forms */
        uint8_t bytes[SIXCELL_MAX_BYTES];
        int len = 0;
        sixcell_id_t back = 0;
        CHECK(sixcell_to_bytes(id, bytes, sizeof bytes, &len) == SIXCELL_OK, "to_bytes");
        CHECK(len == (2 * level + 4 + 7) / 8, "bytes %d at level %d", len, level);
        CHECK(sixcell_from_bytes(bytes, len, &back) == SIXCELL_OK && back == id, "bytes round trip");

        char text[SIXCELL_TEXT_SIZE];
        CHECK(sixcell_to_text(id, text, sizeof text) == SIXCELL_OK, "to_text");
        CHECK((int)strlen(text) == (2 * level + 4 + 4) / 5, "text %s at level %d", text, level);
        CHECK(sixcell_from_text(text, &back) == SIXCELL_OK && back == id, "text round trip %s", text);
    }
}

/* --- Cell sizes stay within the documented spread --- */
static void test_cell_sizes(void) {
    const int level = 16;
    double lo = 1e30, hi = 0, edges = 0;
    for (int n = 0; n < 200000; n++) {
        double lat, lon;
        rand_point(&lat, &lon);
        sixcell_point_t c[4];
        sixcell_corners(enc(lat, lon, level), c);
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
        if (longest / shortest > edges) edges = longest / shortest;
    }
    CHECK(hi / lo < 2.15, "area spread %.3f", hi / lo);
    CHECK(edges < 1.5, "edge ratio %.3f", edges);
    printf("Level %d: areas spread %.3fx, longest edge / shortest %.3f\n", level, hi / lo, edges);
    double avg = sixcell_cell_size_m(level);
    CHECK(sqrt(lo) < avg && sqrt(hi) > avg, "average %.1f outside [%.1f, %.1f]", avg, sqrt(lo), sqrt(hi));
}

/* --- Neighbors --- */
static void check_neighbors(sixcell_id_t id, int offset, int want) {
    sixcell_id_t out[25];
    int count = -1;
    CHECK(sixcell_neighbors(id, offset, out, 25, &count) == SIXCELL_OK, "neighbors");
    CHECK(count == want, "%d neighbors, want %d", count, want);

    int level = sixcell_level(id);
    double size = sixcell_cell_size_m(level);
    sixcell_point_t c, p, cc[4], nc[4];
    sixcell_center(id, &c);
    sixcell_corners(id, cc);
    int has_center = 0, edge_neighbors = 0;
    for (int i = 0; i < count; i++) {
        if (out[i] == id) has_center = 1;
        /* A neighbor sharing two corners shares an edge */
        sixcell_corners(out[i], nc);
        int shared = 0;
        for (int a = 0; a < 4; a++)
            for (int b = 0; b < 4; b++)
                if (dist_m(cc[a].lat, cc[a].lon, nc[b].lat, nc[b].lon) < 1e-3 * size) shared++;
        if (out[i] != id && shared == 2) edge_neighbors++;
        CHECK(sixcell_level(out[i]) == level, "neighbor level %d", sixcell_level(out[i]));
        for (int j = i + 1; j < count; j++)
            CHECK(out[i] != out[j], "duplicate neighbor");
        sixcell_center(out[i], &p);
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
        int level = 3 + n % (SIXCELL_MAX_LEVEL - 2);
        int offset = (n % 3 == 0) ? 2 : 1;
        sixcell_id_t id = enc(lat, lon, level);
        /* Skip cells within reach of a cube corner, where fewer cells exist */
        sixcell_point_t c;
        sixcell_center(id, &c);
        double corner_lat = asin(1.0 / sqrt(3.0)) * 180.0 / PI_;
        int near_corner = 0;
        for (int k = 0; k < 8; k++) {
            double clat = (k & 4) ? -corner_lat : corner_lat;
            double clon = -135.0 + 90.0 * (k & 3);
            if (dist_m(c.lat, c.lon, clat, clon) < 4.0 * offset * sixcell_cell_size_m(level))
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
    sixcell_id_t corner = enc(corner_lat + 1e-7, 45.0 + 1e-7, 20);
    check_neighbors(corner, 1, 8);
    sixcell_id_t out[25];
    int count;

    /* Errors and limits */
    sixcell_id_t id = enc(43.12345, 83.12345, 20);
    CHECK(sixcell_neighbors(id, 1, out, 4, &count) == SIXCELL_ERR_BUFFER_OVERFLOW, "overflow");
    CHECK(count == 4, "overflow count %d", count);
    CHECK(sixcell_neighbors(id, 0, out, 1, &count) == SIXCELL_OK && count == 1 && out[0] == id, "offset 0");
    CHECK(sixcell_neighbors(id, -1, out, 25, &count) == SIXCELL_ERR_INVALID_ID, "offset -1");
    CHECK(sixcell_neighbors(enc(1, 1, 1), 2, out, 25, &count) == SIXCELL_ERR_INVALID_ID, "offset >= 2^level");
    CHECK(sixcell_neighbors(0, 1, out, 25, &count) == SIXCELL_ERR_INVALID_ID, "invalid id");
}

/* --- Input validation --- */
static void test_rejects(void) {
    sixcell_id_t id;
    double nan = sqrt(-1.0);
    CHECK(sixcell_encode(90.001, 0, 10, &id) == SIXCELL_ERR_LAT_RANGE, "lat 90.001");
    CHECK(sixcell_encode(nan, 0, 10, &id) == SIXCELL_ERR_LAT_RANGE, "lat NaN");
    CHECK(sixcell_encode(0, -180.001, 10, &id) == SIXCELL_ERR_LON_RANGE, "lon -180.001");
    CHECK(sixcell_encode(0, nan, 10, &id) == SIXCELL_ERR_LON_RANGE, "lon NaN");
    CHECK(sixcell_encode(0, 0, -1, &id) == SIXCELL_ERR_LEVEL_RANGE, "level -1");
    CHECK(sixcell_encode(0, 0, 31, &id) == SIXCELL_ERR_LEVEL_RANGE, "level 31");
    CHECK(sixcell_encode(0, 0, 10, NULL) == SIXCELL_ERR_BUFFER_OVERFLOW, "NULL id");

    /* Invalid IDs: no marker, face 6 or 7, marker at an odd bit, no marker under face bits */
    sixcell_id_t bad[] = { 0, ((sixcell_id_t)6 << 61) | 1, ((sixcell_id_t)7 << 61) | 1,
                            ((sixcell_id_t)1 << 61) | 2, (sixcell_id_t)1 << 62 };
    sixcell_point_t p;
    for (unsigned k = 0; k < sizeof(bad) / sizeof(bad[0]); k++) {
        CHECK(sixcell_level(bad[k]) == -1, "level of bad id %u", k);
        CHECK(sixcell_center(bad[k], &p) == SIXCELL_ERR_INVALID_ID, "center of bad id %u", k);
    }

    id = enc(43.12345, 83.12345, 20);
    sixcell_id_t parent;
    CHECK(sixcell_parent(id, 21, &parent) == SIXCELL_ERR_LEVEL_RANGE, "finer parent");
    CHECK(sixcell_parent(id, 20, &parent) == SIXCELL_OK && parent == id, "same-level parent");

    /* Bytes: wrong length or a missing marker */
    uint8_t b[SIXCELL_MAX_BYTES];
    int len;
    sixcell_to_bytes(id, b, sizeof b, &len);
    CHECK(sixcell_to_bytes(id, b, len - 1, &len) == SIXCELL_ERR_BUFFER_OVERFLOW, "small byte buffer");
    sixcell_to_bytes(id, b, sizeof b, &len);
    sixcell_id_t back;
    /* Dropping bytes can leave a valid coarser cell, but never this one */
    CHECK(sixcell_from_bytes(b, len - 1, &back) != SIXCELL_OK || back != id, "short bytes");
    b[len] = 0;
    CHECK(sixcell_from_bytes(b, len + 1, &back) == SIXCELL_ERR_INVALID_ID, "padded bytes");
    CHECK(sixcell_from_bytes(b, 0, &back) == SIXCELL_ERR_INVALID_ID, "no bytes");

    /* Text */
    char text[SIXCELL_TEXT_SIZE];
    sixcell_to_text(id, text, sizeof text);
    CHECK(sixcell_to_text(id, text, (int)strlen(text)) == SIXCELL_ERR_BUFFER_OVERFLOW, "small text buffer");
    for (char *c = text; *c; c++) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c - 'A' + 'a');
    CHECK(sixcell_from_text(text, &back) == SIXCELL_OK && back == id, "lowercase");
    const char *bad_text[] = {
        "",
        "7NRYJQZPF40",    /* level 22 ID with a character too many */
        "7NRYJQZPFI", "7NRYJQZPFL", "7NRYJQZPFO", "7NRYJQZPFU", "7NRYJQZPF-",
        "Z0",             /* face 7 */
        "7NRYJQZPF4Z77",  /* sets the padding bit past the end of a level 30 ID */
        "7NRYJQZPF4Z760", /* 14 characters */
    };
    for (unsigned k = 0; k < sizeof(bad_text) / sizeof(bad_text[0]); k++)
        CHECK(sixcell_from_text(bad_text[k], &back) == SIXCELL_ERR_INVALID_ID, "accepted \"%s\"", bad_text[k]);
}

/* --- The documented size claims --- */
static void test_form_sizes(void) {
    for (int level = 0; level <= SIXCELL_MAX_LEVEL; level++) {
        int with_marker = (2 * level + 4 + 7) / 8, without = (2 * level + 3 + 7) / 8;
        CHECK(with_marker == without, "level %d: marker costs a byte", level);
        int t_with = (2 * level + 4 + 4) / 5, t_without = (2 * level + 3 + 4) / 5;
        int listed = (level % 5 == 1);
        CHECK((t_with != t_without) == listed, "level %d: text claim", level);
    }
}

/* --- Every line of a file written by s2_reference.py --- */
static int near_deg(double a, double b) {
    double d = fabs(a - b);
    return d < 1e-9 || fabs(d - 360.0) < 1e-9; /* +-180 are the same longitude */
}

static void test_s2_file(const char *path) {
    FILE *f = fopen(path, "r");
    CHECK(f != NULL, "cannot open %s", path);
    if (!f) return;
    char kind[2];
    long lines = 0;
    while (fscanf(f, "%1s", kind) == 1) {
        lines++;
        unsigned long long id;
        if (kind[0] == 'E') {
            double lat, lon;
            int level;
            if (fscanf(f, "%lf %lf %d %llx", &lat, &lon, &level, &id) != 4) break;
            sixcell_id_t got = enc(lat, lon, level);
            CHECK(got == id, "encode(%.17g, %.17g, %d) = %016llx, S2 has %016llx",
                  lat, lon, level, (unsigned long long)got, id);
        } else if (kind[0] == 'G') {
            double v[10];
            if (fscanf(f, "%llx", &id) != 1) break;
            for (int k = 0; k < 10; k++)
                if (fscanf(f, "%lf", &v[k]) != 1) break;
            sixcell_point_t c, corner[4];
            CHECK(sixcell_center(id, &c) == SIXCELL_OK, "center");
            /* At a pole any longitude names the same point */
            CHECK(near_deg(c.lat, v[0]) && (near_deg(c.lon, v[1]) || fabs(v[0]) > 90 - 1e-9),
                  "center of %016llx", id);
            CHECK(sixcell_corners(id, corner) == SIXCELL_OK, "corners");
            for (int k = 0; k < 4; k++)
                CHECK(near_deg(corner[k].lat, v[2 + 2 * k]) &&
                      (near_deg(corner[k].lon, v[3 + 2 * k]) || fabs(v[2 + 2 * k]) > 90 - 1e-9),
                      "corner %d of %016llx: %.12f %.12f, S2 has %.12f %.12f", k, id,
                      corner[k].lat, corner[k].lon, v[2 + 2 * k], v[3 + 2 * k]);
        } else if (kind[0] == 'N') {
            int want;
            if (fscanf(f, "%llx %d", &id, &want) != 2 || want > 9) break;
            unsigned long long s2[9];
            for (int k = 0; k < want; k++)
                if (fscanf(f, "%llx", &s2[k]) != 1) break;
            sixcell_id_t out[9];
            int count = 0;
            CHECK(sixcell_neighbors(id, 1, out, 9, &count) == SIXCELL_OK, "neighbors");
            /* Same set: same size, no duplicates (checked elsewhere), each in S2's */
            CHECK(count == want, "%016llx: %d neighbors, S2 has %d", id, count, want);
            for (int k = 0; k < count; k++) {
                int found = 0;
                for (int m = 0; m < want; m++) found |= (out[k] == s2[m]);
                CHECK(found, "%016llx: neighbor %016llx not in S2's", id, (unsigned long long)out[k]);
            }
        } else {
            break;
        }
    }
    CHECK(feof(f), "%s: unreadable line %ld", path, lines + 1);
    CHECK(lines > 0, "%s: no lines", path);
    fclose(f);
    printf("%ld S2 reference lines\n", lines);
}

int main(int argc, char **argv) {
    if (argc > 1)
        test_s2_file(argv[1]);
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
