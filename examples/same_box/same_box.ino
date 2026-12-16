/**
 * SixCell Same Box Example - raise an alert when two positions are close.
 *
 * Two positions a metre apart can still fall on opposite sides of a cell
 * edge, so comparing their cells alone misses some close pairs. Comparing
 * one cell with the 3x3 block around the other catches every pair closer
 * than one cell, using integer math only.
 *
 * Pick the level from the alert distance: cells at least that size. Cell
 * sizes vary up to about 1.4x from the average, so a match means "roughly
 * within a cell or two", not an exact radius. For an exact radius, use this
 * as a quick filter, then compare the real distance.
 */
#include <Arduino.h>
#include <SixCell.h>

static const int ALERT_LEVEL = 17; /* average cell edge about 70 m */

/* True when cell b is cell a or one of the cells around it */
static bool same_box_or_next_to_it(sixcell_id_t a, sixcell_id_t b) {
    sixcell_id_t block[9];
    int count;
    if (sixcell_neighbors(a, 1, block, 9, &count) != SIXCELL_OK)
        return false;
    for (int k = 0; k < count; k++)
        if (block[k] == b)
            return true;
    return false;
}

static void check(const char *label, double lat1, double lon1, double lat2, double lon2) {
    sixcell_id_t a, b;
    sixcell_encode(lat1, lon1, ALERT_LEVEL, &a);
    sixcell_encode(lat2, lon2, ALERT_LEVEL, &b);
    Serial.print(label);
    Serial.print(a == b ? "same cell" : "different cells");
    Serial.println(same_box_or_next_to_it(a, b) ? ", ALERT" : ", no alert");
}

void setup() {
    Serial.begin(115200);
    delay(1000);

    check("Same spot:       ", 37.8199, -122.4783, 37.8199, -122.4783);
    check("2 m apart:       ", 37.8199, -122.4783, 37.81992, -122.4783);
    check("Across an edge:  ", 0.0, 44.99999, 0.0, 45.00001);
    check("1 km apart:      ", 37.8199, -122.4783, 37.8289, -122.4783);
}

void loop() {
    /* Nothing to do */
}
