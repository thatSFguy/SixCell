/**
 * GARSplus - Worldwide nested grid cells in a 64-bit ID
 *
 * The globe is projected onto the six faces of a cube. Each face is split
 * into 2x2 cells, each cell again into 2x2, and so on down to level 30.
 * At one level, cell areas vary by at most about 1.4x around the globe, and
 * a cell's longest edge is at most about 1.4 times its shortest.
 *
 * A cell ID is a uint64_t laid out from the top bit down:
 *
 *   [face: 3 bits][2 bits per level, level 1 first][1][zeros]
 *
 * The lowest set bit marks the level, so an ID describes itself and costs
 * one bit more than its position. Because coarse levels come first, a
 * cell's ID shares its leading bits with every cell inside it, and the IDs
 * of all cells inside a cell form one contiguous range.
 *
 * Average cell edge (garsplus_cell_size_m): level 13 ~1.1 km, 17 ~70 m,
 * 20 ~8.8 m, 22 ~2.2 m, 23 ~1.1 m, 30 ~9 mm.
 *
 * Compact forms carry only the bits a level needs (ceil((2*level+4)/8)
 * bytes, or ceil((2*level+4)/5) base32 characters): 6 bytes or 10
 * characters at level 22. When both sides already know the level, dropping
 * the level marker would save one bit. In the byte form that bit always
 * falls in padding, so it is already as short as a level-less form; text
 * would be one character shorter only at levels 1, 6, 11, 16, 21 and 26.
 *
 * Only the projection (encode, and the center and corners of a cell) uses
 * floating point; everything working on IDs is integer math. With 32-bit
 * doubles (AVR), positions are good to about level 20.
 */

#ifndef GARSPLUS_H
#define GARSPLUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Constants --- */
#define GARSPLUS_MAX_LEVEL    30
#define GARSPLUS_MAX_BYTES    8     /* Longest byte form (level 29 or 30) */
#define GARSPLUS_TEXT_SIZE    14    /* Longest text form + null terminator */

typedef uint64_t garsplus_id_t;

/* --- Error codes --- */
typedef enum {
    GARSPLUS_OK = 0,
    GARSPLUS_ERR_LAT_RANGE,
    GARSPLUS_ERR_LON_RANGE,
    GARSPLUS_ERR_LEVEL_RANGE,
    GARSPLUS_ERR_INVALID_ID,
    GARSPLUS_ERR_BUFFER_OVERFLOW
} garsplus_err_t;

typedef struct {
    double lat;
    double lon;
} garsplus_point_t;

/* --- Core API --- */

/**
 * Encode a position as the ID of the cell at `level` that contains it.
 *
 * @param lat   Latitude in degrees  (-90 <= lat <= 90)
 * @param lon   Longitude in degrees (-180 <= lon <= 180)
 * @param level 0 (a whole cube face) to GARSPLUS_MAX_LEVEL
 */
garsplus_err_t garsplus_encode(double lat, double lon, int level,
                               garsplus_id_t *id);

/** Level of a cell ID, or -1 if the ID is not valid. */
int garsplus_level(garsplus_id_t id);

/** Center of a cell. */
garsplus_err_t garsplus_center(garsplus_id_t id, garsplus_point_t *center);

/** Corners of a cell, in order around it. Cells are not lat/lon rectangles. */
garsplus_err_t garsplus_corners(garsplus_id_t id, garsplus_point_t corners[4]);

/**
 * The cell at a coarser (or the same) level that contains `id`.
 * A contains B when garsplus_parent(B, level of A) gives A.
 */
garsplus_err_t garsplus_parent(garsplus_id_t id, int level,
                               garsplus_id_t *parent);

/**
 * Cells within `offset` cells of `id`, including `id` itself: 1 = 3x3,
 * 2 = 5x5. Listed row by row in the cell's own face grid, so not in
 * geographic order. The block continues across cube edges; next to the 8
 * corners of the cube, where three faces meet, it has fewer than
 * (2*offset+1)^2 cells. `offset` must be smaller than 2^level.
 * Integer math only.
 *
 * @param max_count    Entries in `out`; (2*offset+1)^2 always suffices
 * @param actual_count Receives the number written, also on overflow
 */
garsplus_err_t garsplus_neighbors(garsplus_id_t id, int offset,
                                  garsplus_id_t *out, int max_count,
                                  int *actual_count);

/** Average edge length in meters of cells at a level. */
double garsplus_cell_size_m(int level);

/* --- Compact forms --- */

/**
 * Write the ID as ceil((2*level+4)/8) big-endian bytes; *len receives the
 * count. GARSPLUS_MAX_BYTES always suffices.
 */
garsplus_err_t garsplus_to_bytes(garsplus_id_t id, uint8_t *out, int size,
                                 int *len);

/** Read an ID written by garsplus_to_bytes(). */
garsplus_err_t garsplus_from_bytes(const uint8_t *in, int len,
                                   garsplus_id_t *id);

/**
 * Write the ID as ceil((2*level+4)/5) Crockford base32 characters
 * (0-9, A-Z without I, L, O, U) and a null. GARSPLUS_TEXT_SIZE suffices.
 */
garsplus_err_t garsplus_to_text(garsplus_id_t id, char *out, int size);

/** Read an ID written by garsplus_to_text(). Lowercase is accepted. */
garsplus_err_t garsplus_from_text(const char *text, garsplus_id_t *id);

#ifdef __cplusplus
}
#endif

#endif /* GARSPLUS_H */
