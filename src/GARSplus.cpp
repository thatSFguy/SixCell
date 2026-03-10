/**
 * GARSplus - Core implementation
 */

#include "GARSplus.h"
#include <math.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

/* --- Internal constants --- */

static const char ALPHABET[GARSPLUS_BASE] = {
    'A','B','C','D','E','F','G','H',
    'J','K','L','M','N','P','Q','R',
    'S','T','U','V','W','X','Y','Z'
};

static const double PI = 3.141592653589793;

/* --- Internal helpers --- */

static double deg_to_rad(double deg) {
    return deg * (PI / 180.0);
}

static double rad_to_deg(double rad) {
    return rad * (180.0 / PI);
}

/**
 * Portable fmod that always returns a non-negative result.
 */
static double fmod_positive(double num, double den) {
    double result = fmod(num, den);
    if (result < 0.0) result += den;
    return result;
}

/**
 * Encode a latitude coordinate index as 5 base-24 letters.
 * latcoord is the integer index: floor(abs_lat / latden)
 */
static void encode_lat(uint32_t latcoord, char out[5]) {
    uint32_t rem = latcoord;
    out[0] = ALPHABET[rem / GARSPLUS_POW4]; rem %= GARSPLUS_POW4;
    out[1] = ALPHABET[rem / GARSPLUS_POW3]; rem %= GARSPLUS_POW3;
    out[2] = ALPHABET[rem / GARSPLUS_POW2]; rem %= GARSPLUS_POW2;
    out[3] = ALPHABET[rem / GARSPLUS_POW1]; rem %= GARSPLUS_POW1;
    out[4] = ALPHABET[rem];
}

/**
 * Reverse-lookup a character in the ALPHABET. Returns -1 if not found.
 */
static int alpha_index(char c) {
    for (int i = 0; i < GARSPLUS_BASE; i++) {
        if (ALPHABET[i] == c) return i;
    }
    return -1;
}

/**
 * Decode 5 base-24 latitude letters back to a coordinate index.
 * Returns -1 on invalid input.
 */
static int32_t decode_lat_letters(const char letters[5]) {
    int32_t result = 0;
    int idx;

    idx = alpha_index(letters[0]);
    if (idx < 0) return -1;
    result += (int32_t)idx * GARSPLUS_POW4;

    idx = alpha_index(letters[1]);
    if (idx < 0) return -1;
    result += (int32_t)idx * GARSPLUS_POW3;

    idx = alpha_index(letters[2]);
    if (idx < 0) return -1;
    result += (int32_t)idx * GARSPLUS_POW2;

    idx = alpha_index(letters[3]);
    if (idx < 0) return -1;
    result += (int32_t)idx * GARSPLUS_POW1;

    idx = alpha_index(letters[4]);
    if (idx < 0) return -1;
    result += idx;

    return result;
}

/* --- Public API --- */

double garsplus_londen_calc(double lat_deg, double resolution_m) {
    /*
     * Rhumb line calculation: given a latitude and a distance (in meters)
     * traveling due east (bearing = 90), compute the longitude span covered.
     *
     * Reference: https://www.movable-type.co.uk/scripts/latlong.html
     *
     * With bearing = 90 degrees:
     *   cos(bearing) = 0  =>  deltaphi = 0  =>  phi2 = lat_rad
     *   deltapsi = 0  =>  q = cos(lat_rad)  (E-W course simplification)
     *   sin(bearing) = 1  =>  deltalambda = angDistRad / cos(lat_rad)
     *
     * The full formula is kept (rather than the simplification) for numerical
     * safety near edge cases where floating-point may not yield exact zero.
     */
    double bearing_rad = deg_to_rad(90.0);
    double lon_rad     = deg_to_rad(-180.0);
    double lat_rad     = deg_to_rad(lat_deg);

    double ang_dist = resolution_m / GARSPLUS_EARTH_RADIUS;

    double deltaphi = ang_dist * cos(bearing_rad);
    double phi2     = lat_rad + deltaphi;

    /* Clamp if past a pole */
    if (fabs(phi2) > PI / 2.0) {
        phi2 = (phi2 > 0) ? PI - phi2 : -PI - phi2;
    }

    double deltapsi = log(tan(phi2 / 2.0 + PI / 4.0) /
                          tan(lat_rad / 2.0 + PI / 4.0));

    double q;
    if (fabs(deltapsi) > 1e-11) {
        q = deltaphi / deltapsi;
    } else {
        q = cos(lat_rad); /* E-W course: deltaphi/deltapsi is indeterminate */
    }

    double deltalambda = ang_dist * sin(bearing_rad) / q;
    double result_lon_rad = lon_rad + deltalambda;
    double result_lon_deg = fmod_positive(rad_to_deg(result_lon_rad) + 540.0, 360.0) - 180.0;

    return fabs(-180.0 - result_lon_deg);
}

garsplus_err_t garsplus_encode(double lat, double lon, int resolution,
                               char *out, int out_size) {
    /* Validate inputs */
    if (lat >= 90.0 || lat <= -90.0)
        return GARSPLUS_ERR_LAT_RANGE;
    if (lon > 180.0 || lon < -180.0)
        return GARSPLUS_ERR_LON_RANGE;
    if (resolution < GARSPLUS_RES_MIN || resolution > GARSPLUS_RES_MAX)
        return GARSPLUS_ERR_RES_RANGE;
    if (out_size < GARSPLUS_ID_SIZE)
        return GARSPLUS_ERR_BUFFER_OVERFLOW;

    /* Latitude denominator adjusted by resolution */
    double latden = GARSPLUS_LAT_BASE_DEG / (100.0 / (double)resolution);

    /* Hemisphere */
    char hemi;
    double abs_lat;
    if (lat >= 0.0) {
        hemi = 'A';
        abs_lat = lat;
    } else {
        hemi = 'B';
        abs_lat = -lat;
    }

    /* Latitude band closest to equator (bottom of cell) */
    double lat_band = floor(abs_lat / latden) * latden;

    /* Longitude cell width at this latitude band */
    double londen = garsplus_londen_calc(lat_band, (double)resolution);

    /* Latitude coordinate index */
    uint32_t latcoord = (uint32_t)floor(abs_lat / latden);

    /* Longitude coordinate index */
    double starting_lon = 180.0 + lon;
    uint32_t loncoord = (uint32_t)floor(starting_lon / londen);

    /* Encode latitude as 5 base-24 letters */
    char lat_letters[5];
    encode_lat(latcoord, lat_letters);

    /* Assemble the ID: 4-digit res + hemisphere + 5 lat letters + 8-digit lon */
    snprintf(out, out_size, "%04d%c%c%c%c%c%c%08u",
             resolution,
             hemi,
             lat_letters[0], lat_letters[1], lat_letters[2],
             lat_letters[3], lat_letters[4],
             (unsigned int)loncoord);

    return GARSPLUS_OK;
}

garsplus_err_t garsplus_decode(const char *id, garsplus_bbox_t *bbox) {
    if (!id || !bbox)
        return GARSPLUS_ERR_INVALID_ID;

    /* Verify length */
    if (strlen(id) != GARSPLUS_ID_LEN)
        return GARSPLUS_ERR_INVALID_ID;

    /* Parse resolution (first 4 chars) */
    char res_str[5] = {0};
    memcpy(res_str, id, 4);
    int resolution = atoi(res_str);
    if (resolution < GARSPLUS_RES_MIN || resolution > GARSPLUS_RES_MAX)
        return GARSPLUS_ERR_INVALID_ID;

    /* Parse hemisphere (char 4) */
    char hemi = id[4];
    if (hemi != 'A' && hemi != 'B')
        return GARSPLUS_ERR_INVALID_ID;

    /* Parse latitude letters (chars 5-9) */
    int32_t latcoord = decode_lat_letters(&id[5]);
    if (latcoord < 0)
        return GARSPLUS_ERR_INVALID_ID;

    /* Parse longitude coordinate (chars 10-17) */
    char lon_str[9] = {0};
    memcpy(lon_str, &id[10], 8);
    /* Verify all digits */
    for (int i = 0; i < 8; i++) {
        if (lon_str[i] < '0' || lon_str[i] > '9')
            return GARSPLUS_ERR_INVALID_ID;
    }
    uint32_t loncoord = (uint32_t)strtoul(lon_str, NULL, 10);

    /* Compute latitude denominator */
    double latden = GARSPLUS_LAT_BASE_DEG / (100.0 / (double)resolution);

    /* Reconstruct latitude (absolute value, south edge of cell) */
    double lat_south = (double)latcoord * latden;
    double lat_north = lat_south + latden;

    /* Compute longitude cell width at this latitude */
    double londen = garsplus_londen_calc(lat_south, (double)resolution);

    /* Reconstruct longitude (west edge of cell) */
    double lon_west = (double)loncoord * londen - 180.0;
    double lon_east = lon_west + londen;

    /* Apply hemisphere */
    if (hemi == 'B') {
        double tmp_south = -lat_north;
        double tmp_north = -lat_south;
        lat_south = tmp_south;
        lat_north = tmp_north;
    }

    bbox->lat_south  = lat_south;
    bbox->lat_north  = lat_north;
    bbox->lon_west   = lon_west;
    bbox->lon_east   = lon_east;
    bbox->resolution = resolution;

    return GARSPLUS_OK;
}

garsplus_err_t garsplus_neighbors(const char *id, int offset,
                                  char neighbors[][GARSPLUS_ID_SIZE],
                                  int max_count, int *actual_count) {
    if (!id || !neighbors || !actual_count || offset < 0)
        return GARSPLUS_ERR_INVALID_ID;

    *actual_count = 0;

    /* Decode the center cell */
    garsplus_bbox_t center;
    garsplus_err_t err = garsplus_decode(id, &center);
    if (err != GARSPLUS_OK)
        return err;

    int resolution = center.resolution;
    double latden = GARSPLUS_LAT_BASE_DEG / (100.0 / (double)resolution);

    /* Determine hemisphere and base absolute latitude */
    char hemi = id[4];
    double base_abs_lat;
    if (hemi == 'B') {
        base_abs_lat = -center.lat_north; /* south edge in absolute terms */
    } else {
        base_abs_lat = center.lat_south;
    }

    double base_lon = center.lon_west;

    /* Iterate over the lat/lon grid around the center cell */
    double lat_min = base_abs_lat - (double)offset * latden;
    /* Add a small margin (latden/2.1) to avoid missing cells due to float rounding */
    double lat_max = base_abs_lat + (double)offset * latden + latden / 2.1;

    int count = 0;
    for (double ilat = lat_min; ilat <= lat_max; ilat += latden) {
        double londen = garsplus_londen_calc(ilat, (double)resolution);

        /* Compute the actual latitude to encode (apply hemisphere) */
        double encode_lat_val = (hemi == 'B') ? -ilat : ilat;

        double lon_min = base_lon - ((double)offset * londen - londen / 2.1);
        double lon_max = base_lon + ((double)offset * londen + londen / 2.1);

        for (double ilon = lon_min; ilon <= lon_max; ilon += londen) {
            if (count >= max_count)
                return GARSPLUS_ERR_BUFFER_OVERFLOW;

            err = garsplus_encode(encode_lat_val, ilon, resolution,
                                  neighbors[count], GARSPLUS_ID_SIZE);
            if (err == GARSPLUS_OK) {
                count++;
            }
            /* Skip cells that fall out of valid range (near poles/dateline) */
        }
    }

    *actual_count = count;
    return GARSPLUS_OK;
}
