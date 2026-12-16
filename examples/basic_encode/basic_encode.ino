/**
 * SixCell Basic Example - encode a position, read the cell back, and check
 * that this board computes the same IDs as Google's S2 library.
 */
#include <Arduino.h>
#include <SixCell.h>

static void print_point(const char *label, const sixcell_point_t &p) {
    Serial.print(label);
    Serial.print(p.lat, 7);
    Serial.print(", ");
    Serial.println(p.lon, 7);
}

/* Print a 64-bit ID as 16 hex digits, the way S2 tools show cell IDs */
static void print_hex64(uint64_t v) {
    for (int shift = 60; shift >= 0; shift -= 4)
        Serial.print((unsigned)(v >> shift) & 15, HEX);
}

/* Known IDs from S2: if any differ, this board's math disagrees with S2 */
static void self_check() {
    struct { double lat, lon; int level; const char *text; } known[] = {
        {43.12345, 83.12345, 22, "71RH3NB72C"},
        {43.12345, 83.12345, 17, "71RH3NB4"},
        {-33.8568, 151.2153, 22, "DC9AWSMGEC"},
    };
    int bad = 0;
    for (unsigned k = 0; k < sizeof(known) / sizeof(known[0]); k++) {
        sixcell_id_t id;
        char text[SIXCELL_TEXT_SIZE];
        sixcell_encode(known[k].lat, known[k].lon, known[k].level, &id);
        sixcell_to_text(id, text, sizeof(text));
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
    int level = 22; /* about 2.2 m; see sixcell_cell_size_m() */

    /* Encode */
    sixcell_id_t id;
    sixcell_err_t err = sixcell_encode(lat, lon, level, &id);
    if (err != SIXCELL_OK) {
        Serial.print("Encode error: ");
        Serial.println(err);
        return;
    }

    /* Text form, e.g. for logs or a UI */
    char text[SIXCELL_TEXT_SIZE];
    sixcell_to_text(id, text, sizeof(text));
    Serial.print("Cell: ");
    Serial.println(text);

    /* The same cell as a 64-bit S2 cell ID */
    Serial.print("S2 cell ID: 0x");
    print_hex64(id);
    Serial.println();

    /* Byte form, e.g. for a radio packet */
    uint8_t bytes[SIXCELL_MAX_BYTES];
    int len;
    sixcell_to_bytes(id, bytes, sizeof(bytes), &len);
    Serial.print("Bytes: ");
    Serial.println(len);

    /* Where the cell is */
    sixcell_point_t center;
    sixcell_center(id, &center);
    print_point("Center: ", center);
    Serial.print("Cell size (m): ");
    Serial.println(sixcell_cell_size_m(level));

    /* The coarser cell that contains it */
    sixcell_id_t parent;
    sixcell_parent(id, 17, &parent);
    sixcell_to_text(parent, text, sizeof(text));
    Serial.print("Level 17 parent: ");
    Serial.println(text);

    /* The 3x3 block around it */
    sixcell_id_t block[9];
    int count;
    sixcell_neighbors(id, 1, block, 9, &count);
    Serial.print("Neighbors: ");
    Serial.println(count);

    self_check();
}

void loop() {
    /* Nothing to do */
}
