/**
 * GARSplus Basic Example - encode a position, read the cell back, and check
 * that this board computes the same IDs as every other platform.
 */
#include <Arduino.h>
#include <GARSplus.h>

static void print_point(const char *label, const garsplus_point_t &p) {
    Serial.print(label);
    Serial.print(p.lat, 7);
    Serial.print(", ");
    Serial.println(p.lon, 7);
}

/* Known IDs: if any differ, this board's math disagrees with other platforms */
static void self_check() {
    struct { double lat, lon; int level; const char *text; } known[] = {
        {43.12345, 83.12345, 22, "7NRYJQZPF4"},
        {43.12345, 83.12345, 17, "7NRYJQZM"},
        {-33.8568, 151.2153, 22, "EHH7T0M74C"},
    };
    int bad = 0;
    for (unsigned k = 0; k < sizeof(known) / sizeof(known[0]); k++) {
        garsplus_id_t id;
        char text[GARSPLUS_TEXT_SIZE];
        garsplus_encode(known[k].lat, known[k].lon, known[k].level, &id);
        garsplus_to_text(id, text, sizeof(text));
        if (strcmp(text, known[k].text) != 0) {
            Serial.print("Self-check FAILED: got ");
            Serial.print(text);
            Serial.print(", want ");
            Serial.println(known[k].text);
            bad++;
        }
    }
    if (!bad)
        Serial.println("Self-check passed");
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    double lat = 43.12345;
    double lon = 83.12345;
    int level = 22; /* about 2.2 m; see garsplus_cell_size_m() */

    /* Encode */
    garsplus_id_t id;
    garsplus_err_t err = garsplus_encode(lat, lon, level, &id);
    if (err != GARSPLUS_OK) {
        Serial.print("Encode error: ");
        Serial.println(err);
        return;
    }

    /* Text form, e.g. for logs or a UI */
    char text[GARSPLUS_TEXT_SIZE];
    garsplus_to_text(id, text, sizeof(text));
    Serial.print("Cell: ");
    Serial.println(text);

    /* Byte form, e.g. for a radio packet */
    uint8_t bytes[GARSPLUS_MAX_BYTES];
    int len;
    garsplus_to_bytes(id, bytes, sizeof(bytes), &len);
    Serial.print("Bytes: ");
    Serial.println(len);

    /* Where the cell is */
    garsplus_point_t center;
    garsplus_center(id, &center);
    print_point("Center: ", center);
    Serial.print("Cell size (m): ");
    Serial.println(garsplus_cell_size_m(level));

    /* The coarser cell that contains it */
    garsplus_id_t parent;
    garsplus_parent(id, 17, &parent);
    garsplus_to_text(parent, text, sizeof(text));
    Serial.print("Level 17 parent: ");
    Serial.println(text);

    /* The 3x3 block around it */
    garsplus_id_t block[9];
    int count;
    garsplus_neighbors(id, 1, block, 9, &count);
    Serial.print("Neighbors: ");
    Serial.println(count);

    self_check();
}

void loop() {
    /* Nothing to do */
}
