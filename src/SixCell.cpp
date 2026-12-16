/**
 * SixCell - Core implementation
 *
 * Follows Google's S2 library (s2coords.h, s2cell_id.cc) with its default
 * quadratic projection, so that every ID matches S2's for the same cell.
 *
 * Faces: 0..2 face the +x, +y, +z axes and 3..5 the -x, -y, -z axes
 * (x toward lat 0 lon 0, z toward the north pole). Each face has its own
 * u and v axes (FACE_UV below); u and v run from -1 to 1 across the face.
 * The quadratic warp s = sqrt(1 + 3u) / 2 (mirrored for u < 0) evens out
 * cell sizes; s and t then split into 2^level columns i and rows j.
 */

#include "SixCell.h"
#include <math.h>
#include <string.h>

#define CELLS_MAX ((uint32_t)1 << SIXCELL_MAX_LEVEL)

static const double SC_PI = 3.14159265358979323846;
static const double EARTH_RADIUS_M = 6371000.0;
static const char BASE32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

/* Where a face's u and v axes point, as +/-(1 + index into x, y, z). */
static const int8_t FACE_UV[6][2] = {
    { 2, 3 }, { -1, 3 }, { -1, -2 }, { -3, -2 }, { -3, 1 }, { 2, 1 }
};

/* S2's Hilbert curve tables: quadrant (i bit, j bit) to curve position and
 * back, for each of four orientations, and the orientation change. */
static const uint8_t IJ_TO_POS[4][4] = {
    { 0, 1, 3, 2 }, { 0, 3, 1, 2 }, { 2, 3, 1, 0 }, { 2, 1, 3, 0 }
};
static const uint8_t POS_TO_IJ[4][4] = {
    { 0, 1, 3, 2 }, { 0, 2, 3, 1 }, { 3, 2, 0, 1 }, { 3, 1, 0, 2 }
};
static const uint8_t POS_TO_ORIENTATION[4] = { 1, 0, 0, 3 };

/* --- IDs --- */

/* The level marker bit of a level. */
static uint64_t marker(int level) {
    return (uint64_t)1 << (2 * (SIXCELL_MAX_LEVEL - level));
}

/* Build an ID from a face and the cell's column i and row j at a level. */
static sixcell_id_t make_id(int face, uint32_t i, uint32_t j, int level) {
    uint64_t id = (uint64_t)face;
    int orientation = face & 1;
    for (int k = level - 1; k >= 0; k--) {
        int pos = IJ_TO_POS[orientation][(((i >> k) & 1) << 1) | ((j >> k) & 1)];
        id = (id << 2) | (uint64_t)pos;
        orientation ^= POS_TO_ORIENTATION[pos];
    }
    return ((id << 1) | 1) << (2 * (SIXCELL_MAX_LEVEL - level));
}

/* Split a valid ID into face, i and j at its level. */
static void split_id(sixcell_id_t id, int level, int *face, uint32_t *i, uint32_t *j) {
    int f = (int)(id >> 61), orientation = f & 1;
    uint32_t a = 0, b = 0;
    for (int k = 0; k < level; k++) {
        int pos = (int)(id >> (59 - 2 * k)) & 3;
        int ij = POS_TO_IJ[orientation][pos];
        a = (a << 1) | (uint32_t)(ij >> 1);
        b = (b << 1) | (uint32_t)(ij & 1);
        orientation ^= POS_TO_ORIENTATION[pos];
    }
    *face = f;
    *i = a;
    *j = b;
}

/* --- Projection --- */

/* Read or write axis `code` (a FACE_UV entry) of p. */
static double axis_get(const double p[3], int code) {
    return code < 0 ? -p[-code - 1] : p[code - 1];
}
static void axis_put(double p[3], int code, double v) {
    if (code < 0) p[-code - 1] = -v; else p[code - 1] = v;
}

/* ID of the cell at `level` holding the direction p (need not be unit length). */
static sixcell_id_t from_xyz(const double p[3], int level) {
    double ax = fabs(p[0]), ay = fabs(p[1]), az = fabs(p[2]);
    int a = (ax > ay) ? (ax > az ? 0 : 2) : (ay > az ? 1 : 2);
    int face = a + (p[a] < 0.0 ? 3 : 0);

    uint32_t ij[2];
    for (int k = 0; k < 2; k++) {
        double u = axis_get(p, FACE_UV[face][k]) / fabs(p[a]);
        double s = (u >= 0.0) ? 0.5 * sqrt(1.0 + 3.0 * u) : 1.0 - 0.5 * sqrt(1.0 - 3.0 * u);
        double c = floor(s * (double)CELLS_MAX);
        ij[k] = (c <= 0.0) ? 0 : (c >= (double)(CELLS_MAX - 1)) ? CELLS_MAX - 1 : (uint32_t)c;
    }
    int shift = SIXCELL_MAX_LEVEL - level;
    return make_id(face, ij[0] >> shift, ij[1] >> shift, level);
}

static double st_to_uv(double s) {
    return (s >= 0.5) ? (4.0 * s * s - 1.0) / 3.0 : (1.0 - 4.0 * (1.0 - s) * (1.0 - s)) / 3.0;
}

/* Point at fractions (fi, fj) of the way across a cell, 0..1 each. */
static void cell_point(sixcell_id_t id, int level, double fi, double fj,
                       sixcell_point_t *out) {
    int face;
    uint32_t i, j;
    split_id(id, level, &face, &i, &j);
    double n = ldexp(1.0, level);
    double p[3];
    p[face % 3] = (face < 3) ? 1.0 : -1.0;
    axis_put(p, FACE_UV[face][0], st_to_uv(((double)i + fi) / n));
    axis_put(p, FACE_UV[face][1], st_to_uv(((double)j + fj) / n));
    out->lat = atan2(p[2], sqrt(p[0] * p[0] + p[1] * p[1])) * (180.0 / SC_PI);
    out->lon = atan2(p[1], p[0]) * (180.0 / SC_PI);
}

/* --- Public API --- */

sixcell_err_t sixcell_encode(double lat, double lon, int level,
                             sixcell_id_t *id) {
    /* Written so that NaN fails too */
    if (!(lat >= -90.0 && lat <= 90.0))
        return SIXCELL_ERR_LAT_RANGE;
    if (!(lon >= -180.0 && lon <= 180.0))
        return SIXCELL_ERR_LON_RANGE;
    if (level < 0 || level > SIXCELL_MAX_LEVEL)
        return SIXCELL_ERR_LEVEL_RANGE;
    if (!id)
        return SIXCELL_ERR_BUFFER_OVERFLOW;

    double la = lat * (SC_PI / 180.0), lo = lon * (SC_PI / 180.0);
    double p[3] = { cos(lo) * cos(la), sin(lo) * cos(la), sin(la) };
    *id = from_xyz(p, level);
    return SIXCELL_OK;
}

int sixcell_level(sixcell_id_t id) {
    if (id == 0 || (id >> 61) > 5)
        return -1;
    int tz = 0;
    while (!((id >> tz) & 1))
        tz++;
    if ((tz & 1) || tz > 2 * SIXCELL_MAX_LEVEL)
        return -1;
    return SIXCELL_MAX_LEVEL - tz / 2;
}

sixcell_err_t sixcell_center(sixcell_id_t id, sixcell_point_t *center) {
    int level = sixcell_level(id);
    if (level < 0 || !center)
        return SIXCELL_ERR_INVALID_ID;
    cell_point(id, level, 0.5, 0.5, center);
    return SIXCELL_OK;
}

sixcell_err_t sixcell_corners(sixcell_id_t id, sixcell_point_t corners[4]) {
    int level = sixcell_level(id);
    if (level < 0 || !corners)
        return SIXCELL_ERR_INVALID_ID;
    cell_point(id, level, 0.0, 0.0, &corners[0]);
    cell_point(id, level, 1.0, 0.0, &corners[1]);
    cell_point(id, level, 1.0, 1.0, &corners[2]);
    cell_point(id, level, 0.0, 1.0, &corners[3]);
    return SIXCELL_OK;
}

sixcell_err_t sixcell_parent(sixcell_id_t id, int level,
                             sixcell_id_t *parent) {
    int own = sixcell_level(id);
    if (own < 0 || !parent)
        return SIXCELL_ERR_INVALID_ID;
    if (level < 0 || level > own)
        return SIXCELL_ERR_LEVEL_RANGE;
    uint64_t m = marker(level);
    *parent = (id & ~(2 * m - 1)) | m;
    return SIXCELL_OK;
}

/* Integer version of axis_get(). */
static int64_t axis_get_int(const int64_t p[3], int code) {
    return code < 0 ? -p[-code - 1] : p[code - 1];
}

/*
 * Cell (ni, nj) of `face`, n cells a side, where at most one coordinate
 * lies up to n - 1 cells outside the face. Works in doubled coordinates
 * c = 2 * i + 1 - n (odd, inside the face when |c| < n) and integer x, y, z
 * with the face axis at +/-n. A cell k rows past an edge is folded onto
 * the next face: the coordinate that left becomes that face's axis, and
 * the old axis becomes row k counted inward from the shared edge. The
 * coordinate along the edge carries over unchanged.
 */
static sixcell_id_t grid_cell(int face, int64_t ni, int64_t nj, int64_t n, int level) {
    if (ni >= 0 && ni < n && nj >= 0 && nj < n)
        return make_id(face, (uint32_t)ni, (uint32_t)nj, level);

    int64_t c[2] = { 2 * ni + 1 - n, 2 * nj + 1 - n };
    int k = (c[0] < -n || c[0] > n) ? 0 : 1;        /* the coordinate outside */
    int64_t past = (c[k] < 0 ? -c[k] : c[k]) - n;  /* 2 * rows past - 1 */
    int64_t p[3];
    p[face % 3] = (face < 3) ? n - past : past - n;
    c[k] = (c[k] < 0) ? -n : n;
    for (int t = 0; t < 2; t++) {
        int code = FACE_UV[face][t];
        p[(code < 0 ? -code : code) - 1] = (code < 0) ? -c[t] : c[t];
    }

    int code = FACE_UV[face][k];
    int a = (code < 0 ? -code : code) - 1;           /* the next face's axis */
    int next = a + (p[a] < 0 ? 3 : 0);
    int64_t u = axis_get_int(p, FACE_UV[next][0]);
    int64_t v = axis_get_int(p, FACE_UV[next][1]);
    return make_id(next, (uint32_t)((u + n - 1) / 2), (uint32_t)((v + n - 1) / 2), level);
}

sixcell_err_t sixcell_neighbors(sixcell_id_t id, int offset,
                                sixcell_id_t *out, int max_count,
                                int *actual_count) {
    int level = sixcell_level(id);
    if (level < 0 || !out || !actual_count || offset < 0 ||
        (int64_t)offset >= ((int64_t)1 << level))
        return SIXCELL_ERR_INVALID_ID;
    *actual_count = 0;

    int face;
    uint32_t i, j;
    split_id(id, level, &face, &i, &j);
    int64_t n = (int64_t)1 << level;

    int count = 0;
    for (int64_t nj = (int64_t)j - offset; nj <= (int64_t)j + offset; nj++) {
        for (int64_t ni = (int64_t)i - offset; ni <= (int64_t)i + offset; ni++) {
            if ((ni < 0 || ni >= n) && (nj < 0 || nj >= n))
                continue; /* past a corner of the face: a cube corner, no cell */

            if (count >= max_count) {
                *actual_count = count;
                return SIXCELL_ERR_BUFFER_OVERFLOW;
            }
            out[count++] = grid_cell(face, ni, nj, n, level);
        }
    }
    *actual_count = count;
    return SIXCELL_OK;
}

double sixcell_cell_size_m(int level) {
    if (level < 0 || level > SIXCELL_MAX_LEVEL)
        return 0.0;
    /* Square root of the average cell area: 4 pi R^2 / (6 * 4^level) */
    return ldexp(EARTH_RADIUS_M * sqrt(2.0 * SC_PI / 3.0), -level);
}

/* --- Compact forms --- */

/* Bits a level's compact form carries: face, 2 per level, marker. */
static int form_bits(int level) {
    return 2 * level + 4;
}

sixcell_err_t sixcell_to_bytes(sixcell_id_t id, uint8_t *out, int size,
                                 int *len) {
    int level = sixcell_level(id);
    if (level < 0 || !len)
        return SIXCELL_ERR_INVALID_ID;
    int n = (form_bits(level) + 7) / 8;
    if (!out || size < n)
        return SIXCELL_ERR_BUFFER_OVERFLOW;
    for (int k = 0; k < n; k++)
        out[k] = (uint8_t)(id >> (56 - 8 * k));
    *len = n;
    return SIXCELL_OK;
}

sixcell_err_t sixcell_from_bytes(const uint8_t *in, int len,
                                   sixcell_id_t *id) {
    if (!in || !id || len < 1 || len > SIXCELL_MAX_BYTES)
        return SIXCELL_ERR_INVALID_ID;
    sixcell_id_t v = 0;
    for (int k = 0; k < len; k++)
        v |= (uint64_t)in[k] << (56 - 8 * k);
    int level = sixcell_level(v);
    if (level < 0 || (form_bits(level) + 7) / 8 != len)
        return SIXCELL_ERR_INVALID_ID;
    *id = v;
    return SIXCELL_OK;
}

sixcell_err_t sixcell_to_text(sixcell_id_t id, char *out, int size) {
    int level = sixcell_level(id);
    if (level < 0)
        return SIXCELL_ERR_INVALID_ID;
    int n = (form_bits(level) + 4) / 5;
    if (!out || size < n + 1)
        return SIXCELL_ERR_BUFFER_OVERFLOW;
    for (int k = 0; k < n; k++) {
        int shift = 59 - 5 * k; /* the last character can run past bit 0 */
        uint64_t v = (shift >= 0) ? (id >> shift) : (id << -shift);
        out[k] = BASE32[v & 31];
    }
    out[n] = '\0';
    return SIXCELL_OK;
}

sixcell_err_t sixcell_from_text(const char *text, sixcell_id_t *id) {
    if (!text || !id)
        return SIXCELL_ERR_INVALID_ID;
    int n = (int)strlen(text);
    if (n < 1 || n > SIXCELL_TEXT_SIZE - 1)
        return SIXCELL_ERR_INVALID_ID;

    sixcell_id_t v = 0;
    for (int k = 0; k < n; k++) {
        char c = text[k];
        if (c >= 'a' && c <= 'z')
            c = (char)(c - 'a' + 'A');
        const char *hit = strchr(BASE32, c);
        if (!c || !hit)
            return SIXCELL_ERR_INVALID_ID;
        uint64_t d = (uint64_t)(hit - BASE32);
        int shift = 59 - 5 * k;
        if (shift >= 0) {
            v |= d << shift;
        } else {
            if (d & ((1u << -shift) - 1))
                return SIXCELL_ERR_INVALID_ID; /* bits past the end of the ID */
            v |= d >> -shift;
        }
    }
    int level = sixcell_level(v);
    if (level < 0 || (form_bits(level) + 4) / 5 != n)
        return SIXCELL_ERR_INVALID_ID;
    *id = v;
    return SIXCELL_OK;
}
