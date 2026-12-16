#!/usr/bin/env python3
"""Write reference data from Google's S2 library for `sixcell_test`.

Needs Google's official Python bindings: `pip install s2geometry`.
`make s2check` runs this and then the test program against its output.

Each line is one check:
  E lat lon level id               the cell S2 gives a position
  G id lat lon lat0 lon0 .. lat3 lon3   a cell's center and corners
  N id count id...                 the cell and S2's GetAllNeighbors at its level
IDs are hexadecimal; positions are degrees, printed exactly (repr).
"""
import math
import random
import sys

import s2geometry as s2

rng = random.Random(20261216)
CORNER_LAT = math.degrees(math.asin(1 / math.sqrt(3)))


def random_point():
    return math.degrees(math.asin(rng.uniform(-1, 1))), rng.uniform(-180, 180)


def hard_point():
    """A point on or very near a face edge, a cube corner, a pole or +-180."""
    kind = rng.randrange(6)
    tiny = rng.choice([0.0, 1e-12, -1e-12, 1e-9, -1e-9, 1e-6, -1e-6])
    if kind == 0:  # edges between the four equatorial faces
        return rng.uniform(-40, 40), rng.choice([-135, -45, 45, 135]) + tiny
    if kind == 1:  # edges to the polar faces: lat = atan(|cos| or |sin| of lon)
        lon = rng.uniform(-180, 180)
        lat = math.degrees(math.atan(max(abs(math.cos(math.radians(lon))),
                                         abs(math.sin(math.radians(lon))))))
        return rng.choice([1, -1]) * min(90.0, lat + tiny), lon
    if kind == 2:  # cube corners
        return (rng.choice([1, -1]) * CORNER_LAT + tiny,
                rng.choice([-135, -45, 45, 135]) + rng.choice([0.0, 1e-9, -1e-9]))
    if kind == 3:  # poles
        return rng.choice([90.0, -90.0, 90 - abs(tiny), -90 + abs(tiny)]), rng.uniform(-180, 180)
    if kind == 4:  # the antimeridian
        return rng.uniform(-60, 60), rng.choice([180.0, -180.0, 180 - abs(tiny), -180 + abs(tiny)])
    # GPS-like positions with 7 decimals
    lat, lon = random_point()
    return round(lat, 7), round(lon, 7)


def cell(lat, lon, level):
    return s2.S2CellId(s2.S2LatLng.FromDegrees(lat, lon)).parent(level)


def degrees(point):
    ll = s2.S2LatLng(point)
    return ll.lat().degrees(), ll.lng().degrees()


def main():
    out = sys.stdout
    points = [random_point() for _ in range(60000)] + [hard_point() for _ in range(60000)]
    for n, (lat, lon) in enumerate(points):
        level = n % 31
        c = cell(lat, lon, level)
        out.write(f"E {lat!r} {lon!r} {level} {c.id():x}\n")

        if n % 4 == 0:
            s2cell = s2.S2Cell(c)
            center = c.ToLatLng()
            corners = [degrees(s2cell.GetVertex(k)) for k in range(4)]
            values = [center.lat().degrees(), center.lng().degrees()]
            values += [x for corner in corners for x in corner]
            out.write(f"G {c.id():x} " + " ".join(repr(x) for x in values) + "\n")

        if n % 4 == 1 and level >= 1:
            ids = {c.id()} | {x.id() for x in c.GetAllNeighbors(level)}
            out.write(f"N {c.id():x} {len(ids)} " + " ".join(f"{x:x}" for x in sorted(ids)) + "\n")


if __name__ == "__main__":
    main()
