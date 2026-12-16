/**
 * SixCell - S2 cell IDs for microcontrollers
 *
 * A cell ID here is the same 64-bit number Google's S2 library gives the
 * same cell, so IDs from a device can be read by any S2 tool (BigQuery,
 * Python, Go, Java, JavaScript) and the other way round.
 *
 * The globe is projected onto the six faces of a cube. Each face is split
 * into 2x2 cells, each cell again into 2x2, and so on down to level 30.
 * At one level, cell areas vary by at most about 2.1x around the globe.
 *
 * A cell ID is a uint64_t laid out from the top bit down:
 *
 *   [face: 3 bits][2 bits per level, level 1 first][1][zeros]
 *
 * Each pair of bits picks one of four quadrants, numbered along a Hilbert
 * curve. The lowest set bit marks the level, so an ID describes itself.
 * Because coarse levels come first, the IDs of all cells inside a cell
 * form one contiguous range.
 *
 * Average cell edge (sixcell_cell_size_m): level 13 ~1.1 km, 17 ~70 m,
 * 20 ~8.8 m, 22 ~2.2 m, 23 ~1.1 m, 30 ~9 mm.
 *
 * Compact forms carry only the bits a level needs (ceil((2*level+4)/8)
 * bytes, or ceil((2*level+4)/5) base32 characters): 6 bytes or 10
 * characters at level 22. To turn the byte form back into an S2 cell ID
 * anywhere, pad it with zero bytes to 8 bytes, big-endian.
 *
 * Only the projection (encode, and the center and corners of a cell) uses
 * floating point; everything working on IDs is integer math. With 32-bit
 * doubles (AVR), positions are good to about level 20.
 */

#ifndef SIXCELL_H
#define SIXCELL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Constants --- */
#define SIXCELL_MAX_LEVEL    30
#define SIXCELL_MAX_BYTES    8     /* Longest byte form (level 29 or 30) */
#define SIXCELL_TEXT_SIZE    14    /* Longest text form + null terminator */

typedef uint64_t sixcell_id_t;

/* --- Error codes --- */
typedef enum {
    SIXCELL_OK = 0,
    SIXCELL_ERR_LAT_RANGE,
    SIXCELL_ERR_LON_RANGE,
    SIXCELL_ERR_LEVEL_RANGE,
    SIXCELL_ERR_INVALID_ID,
    SIXCELL_ERR_BUFFER_OVERFLOW
} sixcell_err_t;

typedef struct {
    double lat;
    double lon;
} sixcell_point_t;

/* --- Core API --- */

/**
 * Encode a position as the ID of the cell at `level` that contains it,
 * the same cell S2 gives it.
 *
 * @param lat   Latitude in degrees  (-90 <= lat <= 90)
 * @param lon   Longitude in degrees (-180 <= lon <= 180)
 * @param level 0 (a whole cube face) to SIXCELL_MAX_LEVEL
 */
sixcell_err_t sixcell_encode(double lat, double lon, int level,
                             sixcell_id_t *id);

/** Level of a cell ID, or -1 if the ID is not valid. */
int sixcell_level(sixcell_id_t id);

/** Center of a cell. */
sixcell_err_t sixcell_center(sixcell_id_t id, sixcell_point_t *center);

/**
 * Corners of a cell, counterclockwise as S2 numbers them.
 * Cells are not lat/lon rectangles.
 */
sixcell_err_t sixcell_corners(sixcell_id_t id, sixcell_point_t corners[4]);

/**
 * The cell at a coarser (or the same) level that contains `id`.
 * A contains B when sixcell_parent(B, level of A) gives A.
 */
sixcell_err_t sixcell_parent(sixcell_id_t id, int level,
                             sixcell_id_t *parent);

/**
 * Cells within `offset` cells of `id`, including `id` itself: 1 = 3x3,
 * 2 = 5x5. Listed row by row in the cell's own face grid, so not in
 * geographic order. The block continues across cube edges; next to the 8
 * corners of the cube, where three faces meet, it has fewer than
 * (2*offset+1)^2 cells. `offset` must be smaller than 2^level.
 * Integer math only.
 *
 * With offset 1 these are the cell and the cells S2's GetAllNeighbors
 * gives at its level.
 *
 * @param max_count    Entries in `out`; (2*offset+1)^2 always suffices
 * @param actual_count Receives the number written, also on overflow
 */
sixcell_err_t sixcell_neighbors(sixcell_id_t id, int offset,
                                sixcell_id_t *out, int max_count,
                                int *actual_count);

/** Average edge length in meters of cells at a level. */
double sixcell_cell_size_m(int level);

/* --- Compact forms --- */

/**
 * Write the ID as ceil((2*level+4)/8) big-endian bytes; *len receives the
 * count. SIXCELL_MAX_BYTES always suffices.
 */
sixcell_err_t sixcell_to_bytes(sixcell_id_t id, uint8_t *out, int size,
                               int *len);

/** Read an ID written by sixcell_to_bytes(). */
sixcell_err_t sixcell_from_bytes(const uint8_t *in, int len,
                                 sixcell_id_t *id);

/**
 * Write the ID as ceil((2*level+4)/5) Crockford base32 characters
 * (0-9, A-Z without I, L, O, U) and a null. SIXCELL_TEXT_SIZE suffices.
 */
sixcell_err_t sixcell_to_text(sixcell_id_t id, char *out, int size);

/** Read an ID written by sixcell_to_text(). Lowercase is accepted. */
sixcell_err_t sixcell_from_text(const char *text, sixcell_id_t *id);

#ifdef __cplusplus
}
#endif

#endif /* SIXCELL_H */
