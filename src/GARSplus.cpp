/**
 * GARSplus - Core implementation
 *
 * Faces: 0..2 face the +x, +y, +z axes and 3..5 the -x, -y, -z axes
 * (x toward lat 0 lon 0, z toward the north pole). On the face whose axis
 * is a, a point p projects to u = p[a+1] / |p[a]| and v = p[a+2] / |p[a]|
 * (indices mod 3), both in [-1, 1]. The tangent warp s = atan(u) * 4/pi
 * evens out cell sizes; s and t then split into 2^level cells each.
 */

#include "GARSplus.h"
#include <math.h>
#include <string.h>

#define CELLS_MAX ((uint32_t)1 << GARSPLUS_MAX_LEVEL)

static const double GP_PI = 3.14159265358979323846;
static const double EARTH_RADIUS_M = 6371000.0;
static const char BASE32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* --- Bit helpers --- */

/* Spread the 30 bits of v so bit k moves to bit 2k. */
static uint64_t spread(uint32_t v) {
    uint64_t r = 0;
    for (int k = 0; k < GARSPLUS_MAX_LEVEL; k++)
        r |= (uint64_t)((v >> k) & 1) << (2 * k);
    return r;
}

/* Inverse of spread(): collect bits 0, 2, 4, ... of v. */
static uint32_t gather(uint64_t v) {
    uint32_t r = 0;
    for (int k = 0; k < GARSPLUS_MAX_LEVEL; k++)
        r |= (uint32_t)((v >> (2 * k)) & 1) << k;
    return r;
}

/* The level marker bit of a level. */
static uint64_t marker(int level) {
    return (uint64_t)1 << (2 * (GARSPLUS_MAX_LEVEL - level));
}

/* Build an ID from a face and the cell's column i and row j at a level. */
static garsplus_id_t make_id(int face, uint32_t i, uint32_t j, int level) {
    int shift = GARSPLUS_MAX_LEVEL - level;
    uint64_t pos = (spread(i << shift) << 1) | spread(j << shift);
    return ((uint64_t)face << 61) | (pos << 1) | marker(level);
}

/* Split a valid ID into face, i and j at its level. */
static void split_id(garsplus_id_t id, int level, int *face, uint32_t *i, uint32_t *j) {
    int shift = GARSPLUS_MAX_LEVEL - level;
    uint64_t pos = (id >> 1) & (((uint64_t)1 << 60) - 1);
    *face = (int)(id >> 61);
    *i = gather(pos >> 1) >> shift;
    *j = gather(pos) >> shift;
}

/* --- Projection --- */

/* ID of the cell at `level` holding the direction p (need not be unit length). */
static garsplus_id_t from_xyz(const double p[3], int level) {
    int a = 0;
    if (fabs(p[1]) > fabs(p[a])) a = 1;
    if (fabs(p[2]) > fabs(p[a])) a = 2;
    int face = a + (p[a] < 0.0 ? 3 : 0);
    double m = fabs(p[a]);

    uint32_t ij[2];
    for (int k = 0; k < 2; k++) {
        double s = atan(p[(a + 1 + k) % 3] / m) * (4.0 / GP_PI);
        double c = floor((s + 1.0) * 0.5 * (double)CELLS_MAX);
        ij[k] = (c <= 0.0) ? 0 : (c >= (double)(CELLS_MAX - 1)) ? CELLS_MAX - 1 : (uint32_t)c;
    }
    int shift = GARSPLUS_MAX_LEVEL - level;
    return make_id(face, ij[0] >> shift, ij[1] >> shift, level);
}

/* Direction for face coordinates s, t (|s|, |t| < 2). */
static void face_st_to_xyz(int face, double s, double t, double p[3]) {
    int a = face % 3;
    p[a] = (face < 3) ? 1.0 : -1.0;
    p[(a + 1) % 3] = tan(s * (GP_PI / 4.0));
    p[(a + 2) % 3] = tan(t * (GP_PI / 4.0));
}

static void xyz_to_point(const double p[3], garsplus_point_t *out) {
    out->lat = atan2(p[2], sqrt(p[0] * p[0] + p[1] * p[1])) * (180.0 / GP_PI);
    out->lon = atan2(p[1], p[0]) * (180.0 / GP_PI);
}

/* Point at fractions (fi, fj) of the way across a cell, 0..1 each. */
static void cell_point(garsplus_id_t id, int level, double fi, double fj,
                       garsplus_point_t *out) {
    int face;
    uint32_t i, j;
    split_id(id, level, &face, &i, &j);
    double n = ldexp(1.0, level);
    double p[3];
    face_st_to_xyz(face, ((double)i + fi) / n * 2.0 - 1.0,
                         ((double)j + fj) / n * 2.0 - 1.0, p);
    xyz_to_point(p, out);
}

/* --- Public API --- */

garsplus_err_t garsplus_encode(double lat, double lon, int level,
                               garsplus_id_t *id) {
    /* Written so that NaN fails too */
    if (!(lat >= -90.0 && lat <= 90.0))
        return GARSPLUS_ERR_LAT_RANGE;
    if (!(lon >= -180.0 && lon <= 180.0))
        return GARSPLUS_ERR_LON_RANGE;
    if (level < 0 || level > GARSPLUS_MAX_LEVEL)
        return GARSPLUS_ERR_LEVEL_RANGE;
    if (!id)
        return GARSPLUS_ERR_BUFFER_OVERFLOW;

    if (lon == -180.0)
        lon = 180.0; /* same meridian: give it one cell */

    double la = lat * (GP_PI / 180.0), lo = lon * (GP_PI / 180.0);
    double p[3] = { cos(la) * cos(lo), cos(la) * sin(lo), sin(la) };
    *id = from_xyz(p, level);
    return GARSPLUS_OK;
}

int garsplus_level(garsplus_id_t id) {
    if (id == 0 || (id >> 61) > 5)
        return -1;
    int tz = 0;
    while (!((id >> tz) & 1))
        tz++;
    if ((tz & 1) || tz > 2 * GARSPLUS_MAX_LEVEL)
        return -1;
    return GARSPLUS_MAX_LEVEL - tz / 2;
}

garsplus_err_t garsplus_center(garsplus_id_t id, garsplus_point_t *center) {
    int level = garsplus_level(id);
    if (level < 0 || !center)
        return GARSPLUS_ERR_INVALID_ID;
    cell_point(id, level, 0.5, 0.5, center);
    return GARSPLUS_OK;
}

garsplus_err_t garsplus_corners(garsplus_id_t id, garsplus_point_t corners[4]) {
    int level = garsplus_level(id);
    if (level < 0 || !corners)
        return GARSPLUS_ERR_INVALID_ID;
    cell_point(id, level, 0.0, 0.0, &corners[0]);
    cell_point(id, level, 1.0, 0.0, &corners[1]);
    cell_point(id, level, 1.0, 1.0, &corners[2]);
    cell_point(id, level, 0.0, 1.0, &corners[3]);
    return GARSPLUS_OK;
}

garsplus_err_t garsplus_parent(garsplus_id_t id, int level,
                               garsplus_id_t *parent) {
    int own = garsplus_level(id);
    if (own < 0 || !parent)
        return GARSPLUS_ERR_INVALID_ID;
    if (level < 0 || level > own)
        return GARSPLUS_ERR_LEVEL_RANGE;
    uint64_t m = marker(level);
    *parent = (id & ~(2 * m - 1)) | m;
    return GARSPLUS_OK;
}

/*
 * Cell (ni, nj) of `face` where exactly one coordinate lies up to n cells
 * outside the face: find it on the face across that edge. The grids of two
 * faces meet exactly along their shared edge, and the coordinate along the
 * edge carries over unchanged (see the projection at the top of the file).
 */
static garsplus_id_t across_edge(int face, int64_t ni, int64_t nj, int64_t n, int level) {
    int a = face % 3;
    int positive = face < 3;
    int crosses_s = (ni < 0 || ni >= n);
    int64_t out = crosses_s ? ni : nj;   /* the coordinate that left the face */
    int64_t along = crosses_s ? nj : ni; /* the one that stays on it */
    int64_t k = (out < 0) ? -out : out - n + 1;     /* cells past the edge, 1.. */
    int64_t inward = positive ? n - k : k - 1;      /* row on the next face */
    int next = (a + (crosses_s ? 1 : 2)) % 3 + (out < 0 ? 3 : 0);
    if (crosses_s)
        return make_id(next, (uint32_t)along, (uint32_t)inward, level);
    return make_id(next, (uint32_t)inward, (uint32_t)along, level);
}

garsplus_err_t garsplus_neighbors(garsplus_id_t id, int offset,
                                  garsplus_id_t *out, int max_count,
                                  int *actual_count) {
    int level = garsplus_level(id);
    if (level < 0 || !out || !actual_count || offset < 0 ||
        (int64_t)offset >= ((int64_t)1 << level))
        return GARSPLUS_ERR_INVALID_ID;
    *actual_count = 0;

    int face;
    uint32_t i, j;
    split_id(id, level, &face, &i, &j);
    int64_t n = (int64_t)1 << level;

    int count = 0;
    for (int64_t nj = (int64_t)j - offset; nj <= (int64_t)j + offset; nj++) {
        for (int64_t ni = (int64_t)i - offset; ni <= (int64_t)i + offset; ni++) {
            int i_in = (ni >= 0 && ni < n), j_in = (nj >= 0 && nj < n);
            if (!i_in && !j_in)
                continue; /* past a corner of the face: a cube corner, no cell */

            if (count >= max_count) {
                *actual_count = count;
                return GARSPLUS_ERR_BUFFER_OVERFLOW;
            }
            out[count++] = (i_in && j_in)
                ? make_id(face, (uint32_t)ni, (uint32_t)nj, level)
                : across_edge(face, ni, nj, n, level);
        }
    }
    *actual_count = count;
    return GARSPLUS_OK;
}

double garsplus_cell_size_m(int level) {
    if (level < 0 || level > GARSPLUS_MAX_LEVEL)
        return 0.0;
    /* Square root of the average cell area: 4 pi R^2 / (6 * 4^level) */
    return ldexp(EARTH_RADIUS_M * sqrt(2.0 * GP_PI / 3.0), -level);
}

/* --- Compact forms --- */

/* Bits a level's compact form carries: face, 2 per level, marker. */
static int form_bits(int level) {
    return 2 * level + 4;
}

garsplus_err_t garsplus_to_bytes(garsplus_id_t id, uint8_t *out, int size,
                                 int *len) {
    int level = garsplus_level(id);
    if (level < 0 || !len)
        return GARSPLUS_ERR_INVALID_ID;
    int n = (form_bits(level) + 7) / 8;
    if (!out || size < n)
        return GARSPLUS_ERR_BUFFER_OVERFLOW;
    for (int k = 0; k < n; k++)
        out[k] = (uint8_t)(id >> (56 - 8 * k));
    *len = n;
    return GARSPLUS_OK;
}

garsplus_err_t garsplus_from_bytes(const uint8_t *in, int len,
                                   garsplus_id_t *id) {
    if (!in || !id || len < 1 || len > GARSPLUS_MAX_BYTES)
        return GARSPLUS_ERR_INVALID_ID;
    garsplus_id_t v = 0;
    for (int k = 0; k < len; k++)
        v |= (uint64_t)in[k] << (56 - 8 * k);
    int level = garsplus_level(v);
    if (level < 0 || (form_bits(level) + 7) / 8 != len)
        return GARSPLUS_ERR_INVALID_ID;
    *id = v;
    return GARSPLUS_OK;
}

garsplus_err_t garsplus_to_text(garsplus_id_t id, char *out, int size) {
    int level = garsplus_level(id);
    if (level < 0)
        return GARSPLUS_ERR_INVALID_ID;
    int n = (form_bits(level) + 4) / 5;
    if (!out || size < n + 1)
        return GARSPLUS_ERR_BUFFER_OVERFLOW;
    for (int k = 0; k < n; k++) {
        int shift = 59 - 5 * k; /* the last character can run past bit 0 */
        uint64_t v = (shift >= 0) ? (id >> shift) : (id << -shift);
        out[k] = BASE32[v & 31];
    }
    out[n] = '\0';
    return GARSPLUS_OK;
}

garsplus_err_t garsplus_from_text(const char *text, garsplus_id_t *id) {
    if (!text || !id)
        return GARSPLUS_ERR_INVALID_ID;
    int n = (int)strlen(text);
    if (n < 1 || n > GARSPLUS_TEXT_SIZE - 1)
        return GARSPLUS_ERR_INVALID_ID;

    garsplus_id_t v = 0;
    for (int k = 0; k < n; k++) {
        char c = text[k];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        const char *hit = strchr(BASE32, c);
        if (!c || !hit)
            return GARSPLUS_ERR_INVALID_ID;
        uint64_t d = (uint64_t)(hit - BASE32);
        int shift = 59 - 5 * k;
        if (shift >= 0) {
            v |= d << shift;
        } else {
            if (d & ((1u << -shift) - 1))
                return GARSPLUS_ERR_INVALID_ID; /* bits past the end of the ID */
            v |= d >> -shift;
        }
    }
    int level = garsplus_level(v);
    if (level < 0 || (form_bits(level) + 4) / 5 != n)
        return GARSPLUS_ERR_INVALID_ID;
    *id = v;
    return GARSPLUS_OK;
}
