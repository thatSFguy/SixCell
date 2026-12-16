# SixCell design

SixCell gives microcontrollers S2 cell IDs: the same 64-bit numbers Google's S2 library uses, in a small C library with no dependencies, plus compact byte and text forms for radio links. A 2.2 m cell takes 6 bytes or 10 characters.

## Summary

- **S2-compatible:** every ID equals the one Google's S2 library gives the same position and level. Servers, databases and tools that speak S2 (BigQuery, Python, Go, Java, JavaScript) read device IDs directly.
- **Small on the air:** the byte form carries only the bits a level needs. A 2.2 m cell takes 6 bytes; a 70 m cell 5 bytes.
- **Nested:** every cell sits inside one cell of each coarser level. A cell coarsens by dropping bits, and every cell inside another forms one contiguous ID range.
- **Integer neighbors:** the block of cells around a cell, across cube edges, without floating point.
- **Small firmware:** a minimal ARM program using the whole API is 18,204 bytes.

SixCell grew out of GARSplus. GARSplus 1.x used an 18-character ID; 2.0 introduced a nested cube grid of its own. SixCell keeps that design but adopts S2's exact conventions, so its IDs mean the same thing everywhere.

The cell explorer in [`extras/viewer`](../extras/viewer/index.html) shows every function on a map: encode, decode from text, hex, bytes, an S2 token or a decimal S2 cell ID, parents, neighbors and containment.

## Goals and constraints

- The smallest ID that still names a cell anywhere on Earth, from centimetres to continents.
- The same ID as S2 for the same cell, so devices and servers share one vocabulary.
- Self-describing: an ID carries its own level, so cells of mixed levels can share one field.
- Small and dependency-free: a plain C API with no allocation that runs on microcontrollers.
- The same position gives the same ID on every platform, up to rounding at cell edges.

## Uses

Two kinds of project use it today, and they shaped the design:

- **Proximity alerts (ESP32):** a device raises an alert when two entries fall in the same cell. Two positions a metre apart can still straddle a cell edge, so the check compares one cell with the 3 × 3 block around the other (`examples/same_box`). That needs only `sixcell_neighbors` and integer comparisons.
- **Positions over the air:** a position is sent in as few bytes as possible to save airtime. The byte form is what matters here; text is for logs and screens.

Neither use scans a sorted index by area, but S2 tools on the receiving side do, so the Hilbert order S2 uses costs nothing and helps there.

## The grid

The globe is projected onto the six faces of a cube, and each face is split into 2 × 2 cells, again and again, down to level 30. A position becomes a cell in five steps, exactly as in S2:

1. Turn latitude and longitude into a direction (x, y, z), with x toward 0° N 0° E and z toward the North Pole.
2. The face is the axis with the largest component, with its sign: faces 0 to 2 face +x, +y, +z and faces 3 to 5 face −x, −y, −z.
3. Project onto that face: u and v are two other components, each with the sign and order S2 gives that face, divided by the largest one. Both run from −1 to 1.
4. Warp each with S2's quadratic projection, s = ½ √(1 + 3u) for u ≥ 0 and 1 − ½ √(1 − 3u) below. This evens out cell sizes between the middle and the corners of a face.
5. Split s and t into 2^level equal parts: the cell's column i and row j.

Measured over 200,000 cells at level 16, cell areas vary by at most 2.09×, and a cell's longest edge is at most 1.443 times its shortest. Both match the figures S2 publishes for this projection.

| Level | Average edge | Bytes | Text characters |
| --- | --- | --- | --- |
| 0 | 9,220 km (a cube face) | 1 | 1 |
| 10 | 9.0 km | 3 | 5 |
| 13 | 1.13 km | 4 | 6 |
| 15 | 281 m | 5 | 7 |
| 17 | 70 m | 5 | 8 |
| 18 | 35 m | 5 | 8 |
| 20 | 8.8 m | 6 | 9 |
| 22 | 2.2 m | 6 | 10 |
| 23 | 1.1 m | 7 | 10 |
| 26 | 14 cm | 7 | 12 |
| 30 | 8.6 mm | 8 | 13 |

The average edge is the square root of the average cell area, from `sixcell_cell_size_m()`.

## The ID

A cell ID is S2's `uint64_t`: the face, then two bits per level from coarse to fine, then a single 1 bit that marks the level.

![A cell ID spells its path: face, then one quadrant per level](id-layout.svg)

The colours tie each group of bits to the step it records: the face, the level 1 quadrant, and the level 2 quadrant inside it. Everything after the marker is zero.

| Bits | Holds |
| --- | --- |
| 63 to 61 | Face, 0 to 5 |
| 60 and 59 | Level 1 quadrant, numbered along the Hilbert curve |
| Next pair, and so on | One quadrant per further level |
| The bit after the last pair | 1, the level marker |
| All lower bits | 0 |

Quadrants are numbered along a Hilbert curve, using S2's tables: each cell's four children are visited in a U shape whose orientation depends on the path so far. Consecutive IDs are therefore always neighboring cells, and a range of IDs covers a compact area.

The marker gives these properties, all integer operations:

- **Level:** 30 minus half the number of trailing zero bits.
- **Parent:** clear every bit below the coarser level's marker, then set that marker (`sixcell_parent`).
- **Containment:** A contains B when B's parent at A's level is A.
- **Ranges:** every cell inside A has an ID strictly between A − m and A + m, where m is A's lowest set bit. One range query on a sorted index finds everything inside a cell.
- **Validity:** the face is at most 5 and the marker sits on an even bit at or below bit 60.

## Compact forms

The compact forms carry only the leading bits a level needs, 2 × level + 4 of them, so a coarse cell is short.

- **Bytes**, for packets and storage: the top ⌈(2 × level + 4) / 8⌉ bytes of the ID, most significant first (`sixcell_to_bytes`, `sixcell_from_bytes`). Padding them with zero bytes to eight gives the S2 cell ID back.
- **Text**, for logs, UIs and keys: ⌈(2 × level + 4) / 5⌉ Crockford base32 characters, 0 to 9 and A to Z without I, L, O and U. Lowercase is accepted when reading (`sixcell_to_text`, `sixcell_from_text`).

S2's own text form, the token, is the ID in hexadecimal with trailing zeros removed: 12 characters at level 22, against 10 in base32. The viewer shows both. Where an S2 tool stores IDs as signed 64-bit integers, as BigQuery does, faces 4 and 5 appear as negative numbers; the bits are the same.

When both sides already know the level, the level marker could be dropped, saving one bit. In bytes that never saves anything: 2 × level + 3 is odd, so it never lands on a byte boundary. In text it would save one character, but only at levels 1, 6, 11, 16, 21 and 26. So one form serves both cases.

The length must travel with a compact ID, as a packet field or a string's end. A shortened ID can still decode as some coarser cell, which is not necessarily the parent. To coarsen a cell, use `sixcell_parent`.

## Neighbors

`sixcell_neighbors` returns the block of cells within an offset of a cell (1 gives 3 × 3, 2 gives 5 × 5), using integer math only.

- **Inside a face:** the cells at columns i − offset to i + offset and rows j − offset to j + offset.
- **Across a cube edge:** two faces' grids meet exactly along their shared edge. A cell k rows past the edge is folded onto the next face: the coordinate along the edge carries over, and the cell lands k rows in from the edge. The code works in integer face coordinates and S2's face axes, so it needs no table of edges.
- **At a cube corner:** three faces meet at each of the cube's 8 corners, so a region past a face's corner has no cells. A 3 × 3 block around a corner cell has 8 cells.
- **Same as S2:** with offset 1, the block is the cell and the cells S2's `GetAllNeighbors` gives at its level.
- **Order:** row by row in the cell's own face grid, not in geographic order. Neither current use depends on the order.
- **Limit:** the offset must be smaller than 2^level.

## Determinism across platforms

Floating point is confined to the projection, so devices agree on IDs except for points within rounding error of a cell edge.

- **Floating point:** encoding (sin, cos, sqrt), plus a cell's center and corners (atan2, sqrt).
- **Integer only:** level, parent, containment, neighbors, and the byte and text forms.
- **Rounding:** S2's quadratic projection needs only a square root, which IEEE arithmetic rounds exactly, where GARSplus 2.0 needed atan and tan.
- **The antimeridian:** as in S2, longitudes −180° and 180° land on either side of a cell edge, so they give different cells.
- **AVR:** `double` is 32 bits there, so precision limits the usable levels. The header estimates about level 20 (8.8 m); this has not been measured on a board.
- **On-device check:** the example sketch encodes three positions and compares the results with IDs from S2.

## API and code size

The API is 11 C functions with no allocation.

| Function | Does |
| --- | --- |
| `sixcell_encode` | Position and level to cell ID |
| `sixcell_level` | Level of an ID, or −1 if invalid |
| `sixcell_center` | Center of a cell |
| `sixcell_corners` | A cell's four corners, counterclockwise as in S2 |
| `sixcell_parent` | The containing cell at a coarser level |
| `sixcell_neighbors` | The block of cells around a cell |
| `sixcell_cell_size_m` | Average edge in metres at a level |
| `sixcell_to_bytes` / `sixcell_from_bytes` | Byte form |
| `sixcell_to_text` / `sixcell_from_text` | Text form |

On an ARM Cortex-M4 (gcc 14, `-Os`, newlib-nano, software floating point):

| Measure | GARSplus 1.0.1 | GARSplus 2.0 | SixCell |
| --- | --- | --- | --- |
| Library code alone | 1,916 bytes | 2,877 bytes | 3,515 bytes |
| Minimal program using the whole API | 20,557 bytes | 18,616 bytes | 18,204 bytes |

The library itself grew with the Hilbert tables and the edge folding, but whole programs keep shrinking: SixCell needs no `snprintf`, `strtoul`, `log`, `fmod` or `tan`.

## Migrating from GARSplus

SixCell is a new library: new IDs, a new name, and a new header, `SixCell.h`. The functions keep their GARSplus 2.0 names and arguments with the prefix `sixcell_` instead of `garsplus_`.

- **Stored IDs:** re-encode the original positions. Where only an old ID survives, decode it with the old library and encode its cell's center with SixCell. The result is accurate to the old cell.
- **Fields:** a GARSplus 2.0 field (`uint64_t`, or bytes plus length) works unchanged; only the values differ.
- **Levels:** the same levels have the same average cell sizes as in GARSplus 2.0.

| GARSplus 1.x resolution | SixCell level | Average edge |
| --- | --- | --- |
| 2 m | 22 | 2.2 m |
| 50 m | 17 or 18 | 70 m or 35 m |
| 100 m | 16 or 17 | 141 m or 70 m |
| 1000 m | 13 | 1.13 km |

## Testing

The host test program, run with `make -C extras/test`, passes all 14,096,732 checks under the address and undefined-behaviour sanitizers. It covers:

- **Known IDs:** S2's IDs for fixed positions at several levels, with their text forms.
- **Faces:** each axis direction lands on its face.
- **300,000 random points across all levels:**
  - each point lies near its cell's center, and the center encodes to the same cell;
  - corners lie at about half a diagonal from the center;
  - the parent at a random coarser level equals encoding at that level;
  - the finest cell's ID falls inside its cell's range;
  - byte and text forms round-trip at the documented lengths.
- **Cell sizes:** area spread under 2.15× and edge ratio under 1.5 at level 16.
- **Neighbors:** 50,000 random blocks, face edges and a cube corner. Each block must be complete, have no duplicates, include its center, and have exactly 4 cells sharing an edge with it.
- **Rejected input:** out-of-range and NaN positions, bad levels, malformed IDs, bytes and text.

`make -C extras/test s2check` compares the library with Google's S2 library, through its official Python bindings (`pip install s2geometry`). It writes 179,033 checks and all pass:

- **120,000 encodings,** half of them random and half at hard places: on and next to face edges, cube corners, the poles and the antimeridian, plus GPS-style positions.
- **30,000 cells' centers and corners,** to within 10⁻⁹ degrees.
- **About 29,000 neighbor blocks,** each the same set as S2's `GetAllNeighbors`, including blocks at cube corners.

The edge-folding code was broken on purpose in three ways; each version failed between 15,000 and 31,000 checks.

`extras/viewer/check.sh` compares the viewer's JavaScript port with the C library: 261,437 checks, all equal.

## Decisions and open questions

Decided:

- **Hilbert order, S2's conventions:** IDs match S2's, so devices and servers share one vocabulary. Changing the ID format later would break every stored ID, so this was settled before release.
- **Bytes are the form that matters on the air;** text stays for logs and screens.
- **Neighbors stay in face-grid order;** no current use depends on geographic order.

Open:

- [ ] Run the example sketches on each target board. They build for ESP32, nRF52 and RP2040; AVR has not been built.
- [ ] Relative encoding for the radio links: a receiver that knows its own position could recover a nearby cell from only its low bits, saving 2 to 3 bytes per position. It would add two functions and leave the ID format as it is.
