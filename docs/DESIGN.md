# GARSplus 2.0 design

GARSplus 2.0 replaces the 18-character ID with a 64-bit cell ID on a nested cube grid: 6 bytes or 10 characters for a 2.2 m cell, against 19 bytes in 1.x.

## Summary

- **Smaller:** the ID carries only the bits its level needs. A 2.2 m cell takes 6 bytes or 10 text characters; a 70 m cell takes 5 bytes or 8 characters.
- **Nested:** every cell sits inside one cell of each coarser level. A cell coarsens by dropping bits, and every cell inside another forms one contiguous ID range.
- **Integer neighbors:** neighbor lookup uses no floating point and continues across cube edges.
- **Smaller firmware:** a minimal ARM build using the whole API is 1.9 KB smaller than with 1.x (18,616 vs 20,557 bytes).

The trade: cells come in 31 power-of-two levels instead of any size from 2 to 1000 m. Released as v2.0.0.

The cell explorer in [`extras/viewer`](../extras/viewer/index.html) shows every function on a map: encode, decode from text, hex or bytes, parents, neighbors and containment.

## Goals and constraints

- The smallest ID that still names a cell anywhere on Earth, from centimetres to continents.
- Self-describing: an ID carries its own level, so cells of mixed levels can share one field.
- When both sides already know the level, the ID costs no more than the cell's own bits.
- Small and dependency-free: a plain C API with no allocation that runs on microcontrollers.
- The same position gives the same ID on every platform.

Exact sizes in metres, such as 333 m, are no longer a goal. Cells come in levels, each half the edge of the one above.

## Where 1.x spent its bytes

A 1.x ID holds 59 bits of information in 152 bits of text.

| Field | Information | Stored as |
| --- | --- | --- |
| Resolution, 2 to 1000 m | 10 bits | 4 digits, 32 bits |
| Hemisphere and latitude row | 24 bits | 6 letters, 48 bits |
| Longitude column | 25 bits | 8 digits, 64 bits |
| Total | 59 bits | 18 characters and a null, 152 bits |

Its cells also do not nest: a 50 m cell lies in no particular 100 m cell. And the last cell of each latitude row runs past 180°.

## The grid

The globe is projected onto the six faces of a cube, and each face is split into 2 × 2 cells, again and again, down to level 30. A position becomes a cell in five steps:

1. Turn latitude and longitude into a direction (x, y, z), with x toward 0° N 0° E and z toward the North Pole.
2. The face is the axis with the largest component, with its sign: faces 0 to 2 face +x, +y, +z and faces 3 to 5 face −x, −y, −z.
3. Project onto that face: u and v are the other two components divided by the largest one, each from −1 to 1.
4. Warp each with s = atan(u) × 4/π, which evens out cell sizes between the middle and the corners of a face.
5. Split s and t into 2^level equal parts: the cell's column i and row j.

Measured over 200,000 cells at level 16, cell areas vary by at most 1.414×, and a cell's longest edge is at most 1.414 times its shortest.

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

The average edge is the square root of the average cell area, from `garsplus_cell_size_m()`.

## The ID

A cell ID is a `uint64_t`: the face, then two bits per level from coarse to fine, then a single 1 bit that marks the level.

![A cell ID spells its path: face, then one quadrant per level](id-layout.svg)

The colours tie each group of bits to the step it records: the face, the level 1 quadrant, and the level 2 quadrant inside it. Each quadrant's two bits are its column bit, then its row bit. Everything after the marker is zero.

| Bits | Holds |
| --- | --- |
| 63 to 61 | Face, 0 to 5 |
| 60 and 59 | Level 1 quadrant: one bit of the column, one of the row |
| Next pair, and so on | One quadrant per further level |
| The bit after the last pair | 1, the level marker |
| All lower bits | 0 |

The marker costs one bit and gives these properties, all integer operations:

- **Level:** 30 minus half the number of trailing zero bits.
- **Parent:** clear every bit below the coarser level's marker, then set that marker (`garsplus_parent`).
- **Containment:** A contains B when B's parent at A's level is A.
- **Ranges:** every cell inside A has an ID strictly between A − m and A + m, where m is A's lowest set bit. One range query on a sorted index finds everything inside a cell.
- **Validity:** the face is at most 5 and the marker sits on an even bit at or below bit 60.

Inside a face, quadrants follow Z-order: the column bit, then the row bit. A Hilbert curve would keep more neighbors close in sort order, at the cost of more code.

## Compact forms

The compact forms carry only the leading bits a level needs, 2 × level + 4 of them, so a coarse cell is short.

- **Bytes**, for packets and storage: the top ⌈(2 × level + 4) / 8⌉ bytes of the ID, most significant first (`garsplus_to_bytes`, `garsplus_from_bytes`).
- **Text**, for logs, UIs and keys: ⌈(2 × level + 4) / 5⌉ Crockford base32 characters, 0 to 9 and A to Z without I, L, O and U. Lowercase is accepted when reading (`garsplus_to_text`, `garsplus_from_text`).

When both sides already know the level, the level marker could be dropped, saving one bit. In bytes that never saves anything: 2 × level + 3 is odd, so it never lands on a byte boundary, and the byte count stays the same. In text it would save one character, but only at levels 1, 6, 11, 16, 21 and 26.

So one form serves both cases, and there is no separate level-less API. That keeps the code small and rules out mixing up two look-alike forms.

The length must travel with a compact ID, as a packet field or a string's end. A shortened ID can still decode as some coarser cell, which is not necessarily the parent. To coarsen a cell, use `garsplus_parent`.

## Neighbors

`garsplus_neighbors` returns the block of cells within an offset of a cell (1 gives 3 × 3, 2 gives 5 × 5), using integer math only.

- **Inside a face:** the cells at columns i − offset to i + offset and rows j − offset to j + offset.
- **Across a cube edge:** two faces' grids meet exactly along their shared edge. The coordinate along the edge carries over unchanged, and rows count inward from the edge on the next face.
- **At a cube corner:** three faces meet at each of the cube's 8 corners, so a region past a face's corner has no cells. A 3 × 3 block around a corner cell has 8 cells.
- **Order:** row by row in the cell's own face grid, not in geographic order.
- **Limit:** the offset must be smaller than 2^level.

## Determinism across platforms

Floating point is confined to the projection, so devices agree on IDs except for points within rounding error of a cell edge.

- **Floating point:** encoding (sin, cos, atan), plus a cell's center and corners (tan, atan2).
- **Integer only:** level, parent, containment, neighbors, and the byte and text forms.
- **Compared with 1.x:** 1.x computed every row's cell width with cos, tan and log, and decoding depended on it. 2.0 has no such step.
- **AVR:** `double` is 32 bits there, so precision limits the usable levels. The header estimates about level 20 (8.8 m); this has not been measured on a board.
- **On-device check:** the example sketch encodes three known positions and reports any ID that differs from other platforms.

## API and code size

The API is 11 C functions with no allocation, and a program using all of them builds smaller than with 1.x.

| Function | Does |
| --- | --- |
| `garsplus_encode` | Position and level to cell ID |
| `garsplus_level` | Level of an ID, or −1 if invalid |
| `garsplus_center` | Center of a cell |
| `garsplus_corners` | A cell's four corners, in order around it |
| `garsplus_parent` | The containing cell at a coarser level |
| `garsplus_neighbors` | The block of cells around a cell |
| `garsplus_cell_size_m` | Average edge in metres at a level |
| `garsplus_to_bytes` / `garsplus_from_bytes` | Byte form |
| `garsplus_to_text` / `garsplus_from_text` | Text form |

Compared with 1.0.1 on an ARM Cortex-M4 (gcc 14, `-Os`, newlib-nano, software floating point):

| Measure | 1.x | 2.0 |
| --- | --- | --- |
| Library code alone | 1,916 bytes | 2,877 bytes |
| Minimal program using the whole API | 20,557 bytes | 18,616 bytes |
| Source lines (.cpp and .h) | 467 | 449 |

The whole program shrinks because 2.0 no longer needs `snprintf`, `strtoul`, `log` or `fmod`; it adds `atan`, `atan2`, `sin`, `sqrt` and `ldexp`.

## Migrating from 1.x

2.0 is a breaking change: new IDs, a new API, and version 2.0.0 in `library.json`.

- **Stored IDs:** re-encode the original positions. Where only a 1.x ID survives, decode it with 1.x and encode its cell's center with 2.0. The result is accurate to the old cell.
- **Fields:** replace `char[19]` ID fields with a `uint64_t`, or with the byte form plus its length.
- **Resolution to level:**

| 1.x resolution | 2.0 level | Average edge |
| --- | --- | --- |
| 2 m | 22 | 2.2 m |
| 50 m | 17 or 18 | 70 m or 35 m |
| 100 m | 16 or 17 | 141 m or 70 m |
| 1000 m | 13 | 1.13 km |

## Testing

The host test program, run with `make -C extras/test`, passes all 13,944,164 checks under the address and undefined-behaviour sanitizers. It covers:

- **Known IDs:** fixed text IDs at several levels, which must not change between versions.
- **Faces:** each axis direction lands on its face, and longitudes −180° and 180° give the same cell.
- **300,000 random points across all levels:**
  - each point lies near its cell's center, and the center encodes to the same cell;
  - corners lie at about half a diagonal from the center;
  - the parent at a random coarser level equals encoding at that level;
  - the finest cell's ID falls inside its cell's range;
  - byte and text forms round-trip at the documented lengths.
- **Cell sizes:** area spread under 1.45× and edge ratio under 1.5 at level 16.
- **Neighbors:** 50,000 random blocks, face edges and a cube corner. Each block must be complete, have no duplicates, include its center, and have exactly 4 cells sharing an edge with it.
- **Rejected input:** out-of-range and NaN positions, bad levels, malformed IDs, bytes and text.

The edge-crossing code was broken on purpose in three ways; each version failed about 2,500 checks. The library also compiles without warnings for ARM. It has not been built for AVR or run on a board.

`extras/viewer/check.sh` compares the viewer's JavaScript port with the C library: 261,437 checks, all equal.

## Open questions

- [ ] Which levels does the other project use, and do IDs cross a size-limited link? That decides whether bytes or text is the form that matters.
- [ ] Does anything depend on neighbors coming back in geographic order? 2.0 lists them in face-grid order.
- [ ] Should quadrants follow a Hilbert curve instead of Z-order? It keeps more neighbors close in sorted storage, for more code.
- [ ] Run the example sketch's self-check on each target board, AVR first.
