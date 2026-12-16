# SixCell

S2 cell IDs for microcontrollers.

**[Try the cell explorer →](https://thatsfguy.github.io/SixCell/)** Encode a position, decode an ID, and see any cell, its parents and its neighbors on a map.

SixCell turns a latitude and longitude into a cell ID: the same 64-bit number [Google's S2 library](https://s2geometry.io/) gives that cell. It's a small C library with no dependencies and no allocation, so it runs on an ESP32, nRF52 or RP2040. Its IDs can be read by any S2 tool, from BigQuery to Python.

- **Same IDs as S2.** The test suite checks it against Google's own S2 library at 179,033 positions, cells and neighbor blocks.
- **Small on the air.** The byte form carries only the bits a level needs: 6 bytes for a 2.2 m cell, 5 bytes for 70 m.
- **Nested.** Every cell lies inside one cell of each coarser level, and all the cells inside a cell form one contiguous range of IDs.
- **Integer neighbors.** The 3 × 3 (or larger) block around a cell, across cube edges, without floating point.
- **Small.** About 3.5 KB of code on an ARM Cortex-M4.

## Example

```cpp
#include <SixCell.h>

sixcell_id_t id;
sixcell_encode(37.8199, -122.4783, 22, &id);   // level 22: cells of about 2.2 m

uint8_t bytes[SIXCELL_MAX_BYTES];
int len;
sixcell_to_bytes(id, bytes, sizeof bytes, &len);  // 6 bytes, for a radio packet

char text[SIXCELL_TEXT_SIZE];
sixcell_to_text(id, text, sizeof text);           // "G22RD434HC", for a log or screen
```

See [`examples/basic_encode`](examples/basic_encode/basic_encode.ino) for every function, and [`examples/same_box`](examples/same_box/same_box.ino) for a proximity alert that also catches positions on either side of a cell edge.

## Levels

Cells halve in size at each level, from a whole cube face at level 0 to under a centimetre at level 30.

| Level | Average edge | Bytes | Text |
| --- | --- | --- | --- |
| 10 | 9.0 km | 3 | 5 |
| 13 | 1.13 km | 4 | 6 |
| 17 | 70 m | 5 | 8 |
| 20 | 8.8 m | 6 | 9 |
| 22 | 2.2 m | 6 | 10 |
| 26 | 14 cm | 7 | 12 |
| 30 | 8.6 mm | 8 | 13 |

Cell sizes vary around the globe, by up to about 2.1× in area, exactly as in S2.

## Using the IDs elsewhere

A `sixcell_id_t` is an S2 cell ID. To turn the byte form back into one, pad it with zero bytes to 8 bytes, big-endian:

```python
import s2geometry as s2   # or s2sphere, s2cell

cell_id = int.from_bytes(packet_bytes.ljust(8, b"\0"), "big")
cell = s2.S2CellId(cell_id)
print(cell.level(), cell.ToToken(), cell.ToLatLng())
```

In BigQuery, `S2_CELLIDFROMPOINT(ST_GEOGPOINT(lon, lat), 22)` gives the same cell. BigQuery stores IDs as signed 64-bit integers, so cells on faces 4 and 5 (most of the Americas, and the South Pole) appear as negative numbers; the bits are the same.

## Installing

- **PlatformIO:** add `https://github.com/thatSFguy/SixCell.git` to `lib_deps`.
- **Arduino IDE:** download the repository as a ZIP and use Sketch → Include Library → Add .ZIP Library.
- **Anything else:** copy `src/SixCell.h` and `src/SixCell.cpp` into your project. The code is plain C in a `.cpp` file, with a C header.

## Explorer

The [cell explorer](https://thatsfguy.github.io/SixCell/) is a map page that shows every function: encode a point, decode an ID in any form (text, hex, bytes, an S2 token or a decimal S2 cell ID), and see the cell, its parents and its neighbors. Its source is in [`extras/viewer`](extras/viewer); to run it locally, serve that folder with any web server, for example `python3 -m http.server`, and open it.

## Testing

```sh
make -C extras/test             # 14 million checks, with sanitizers
make -C extras/test s2check     # also compare with Google's S2 (pip install s2geometry)
extras/viewer/check.sh          # compare the explorer's JavaScript with the C library
```

## Design

[docs/DESIGN.md](docs/DESIGN.md) explains the grid, the ID layout, the compact forms, neighbors, precision across platforms, and code size.

## License

MIT. See [LICENSE](LICENSE).
