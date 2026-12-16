/**
 * GARSplus - Worldwide grid cell encoder/decoder
 *
 * Converts lat/lon/resolution into a unique grid cell ID string.
 * Grid cells are resolution-sized squares (in meters) covering the globe.
 *
 * ID format: [4-digit resolution][hemisphere A/B][5 base-24 lat letters][8-digit lon]
 * Example:   0050AAGYJX00427100  (18 chars)
 *
 * The latitude letters use a 24-character alphabet (A-Z, skipping I and O)
 * to avoid confusion with digits 1 and 0.
 *
 * Note for AVR (e.g. Arduino Uno): double is 32 bits there, so at small
 * resolutions positions lose precision and IDs may differ from those computed
 * on platforms with 64-bit doubles.
 */

#ifndef GARSPLUS_H
#define GARSPLUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* --- Constants --- */
#define GARSPLUS_ID_LEN       18    /* Characters in a grid ID (excluding null) */
#define GARSPLUS_ID_SIZE      19    /* Buffer size including null terminator */

#define GARSPLUS_RES_MIN      2
#define GARSPLUS_RES_MAX      1000

#define GARSPLUS_BASE         24    /* Alphabet size (A-Z minus I, O) */

/* Base latitude band width in degrees (~100m at equator) */
#define GARSPLUS_LAT_BASE_DEG 0.0009

/* Earth mean radius in meters (WGS-84 mean) */
#define GARSPLUS_EARTH_RADIUS 6371000.0

/* Base-24 powers for latitude encoding */
#define GARSPLUS_POW4         331776  /* 24^4 */
#define GARSPLUS_POW3         13824   /* 24^3 */
#define GARSPLUS_POW2         576     /* 24^2 */
#define GARSPLUS_POW1         24      /* 24^1 */

/* --- Error codes --- */
typedef enum {
    GARSPLUS_OK = 0,
    GARSPLUS_ERR_LAT_RANGE,
    GARSPLUS_ERR_LON_RANGE,
    GARSPLUS_ERR_RES_RANGE,
    GARSPLUS_ERR_INVALID_ID,
    GARSPLUS_ERR_BUFFER_OVERFLOW
} garsplus_err_t;

/* --- Bounding box (decode result) --- */
typedef struct {
    double lat_south;
    double lat_north;
    double lon_west;
    double lon_east;
    int    resolution;
} garsplus_bbox_t;

/* --- Core API --- */

/**
 * Encode a lat/lon/resolution into a GARSplus grid ID.
 *
 * @param lat        Latitude in degrees  (-90 < lat < 90)
 * @param lon        Longitude in degrees (-180 <= lon <= 180)
 * @param resolution Grid cell size in meters (2..1000)
 * @param out        Output buffer, at least GARSPLUS_ID_SIZE bytes
 * @param out_size   Size of the output buffer
 * @return GARSPLUS_OK on success, error code otherwise
 */
garsplus_err_t garsplus_encode(double lat, double lon, int resolution,
                               char *out, int out_size);

/**
 * Decode a GARSplus grid ID back into a bounding box.
 *
 * @param id   Null-terminated grid ID string (18 chars)
 * @param bbox Output bounding box
 * @return GARSPLUS_OK on success, error code otherwise
 */
garsplus_err_t garsplus_decode(const char *id, garsplus_bbox_t *bbox);

/**
 * Get neighboring cell IDs around a given cell, including the cell itself.
 *
 * IDs are written row by row from south to north, west to east within a row.
 * Rows past a pole and cells past the antimeridian (+/-180) are left out, so
 * fewer than (2*offset+1)^2 IDs may be returned there. The equator is crossed.
 *
 * @param id           Null-terminated grid ID string
 * @param offset       Number of cells in each direction (1 = 3x3, 2 = 5x5, etc.)
 * @param neighbors    Output array of ID buffers
 * @param max_count    Entries in the neighbors array; (2*offset+1)^2 always suffices
 * @param actual_count Receives the number of IDs written, also when the
 *                     array was too small
 * @return GARSPLUS_OK on success, GARSPLUS_ERR_BUFFER_OVERFLOW if max_count
 *         was too small, GARSPLUS_ERR_INVALID_ID for a bad ID or arguments
 */
garsplus_err_t garsplus_neighbors(const char *id, int offset,
                                  char neighbors[][GARSPLUS_ID_SIZE],
                                  int max_count, int *actual_count);

/* --- Utility (exposed for advanced use / testing) --- */

/**
 * Calculate the longitude cell width at a given latitude for a given resolution.
 * Uses rhumb line calculation with bearing 90 degrees.
 */
double garsplus_londen_calc(double lat_deg, double resolution_m);

#ifdef __cplusplus
}
#endif

#endif /* GARSPLUS_H */
