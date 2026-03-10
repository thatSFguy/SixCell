/**
 * GARSplus Basic Example - Encode/Decode a coordinate
 */
#include <Arduino.h>
#include <GARSplus.h>

void setup() {
    Serial.begin(115200);
    delay(1000);

    double lat = 43.12345;
    double lon = 83.12345;
    int    res = 50;

    /* Encode */
    char grid_id[GARSPLUS_ID_SIZE];
    garsplus_err_t err = garsplus_encode(lat, lon, res, grid_id, sizeof(grid_id));

    if (err == GARSPLUS_OK) {
        Serial.print("Encoded: ");
        Serial.println(grid_id);
    } else {
        Serial.print("Encode error: ");
        Serial.println(err);
    }

    /* Decode */
    garsplus_bbox_t bbox;
    err = garsplus_decode(grid_id, &bbox);

    if (err == GARSPLUS_OK) {
        Serial.print("Bounding box: S=");
        Serial.print(bbox.lat_south, 8);
        Serial.print(" N=");
        Serial.print(bbox.lat_north, 8);
        Serial.print(" W=");
        Serial.print(bbox.lon_west, 8);
        Serial.print(" E=");
        Serial.println(bbox.lon_east, 8);
    }
}

void loop() {
    /* Nothing to do */
}
