/**
 * GARSplus in JavaScript: a line-for-line port of src/GARSplus.cpp for the
 * viewer. IDs are BigInt. Each function returns {err, ...}; err is one of
 * GARS.ERR, matching garsplus_err_t. Keep it in step with the C library:
 * extras/viewer/check.sh compares the two.
 */
(function (root) {
  'use strict';
  const MAX_LEVEL = 30, CELLS_MAX = 2 ** 30, PI = Math.PI, EARTH_RADIUS_M = 6371000.0;
  const BASE32 = '0123456789ABCDEFGHJKMNPQRSTVWXYZ';
  const ERR = { OK: 'OK', LAT_RANGE: 'ERR_LAT_RANGE', LON_RANGE: 'ERR_LON_RANGE',
    LEVEL_RANGE: 'ERR_LEVEL_RANGE', INVALID_ID: 'ERR_INVALID_ID', BUFFER_OVERFLOW: 'ERR_BUFFER_OVERFLOW' };
  const MASK64 = (1n << 64n) - 1n;

  function spread(v) {
    let r = 0n;
    for (let k = 0; k < MAX_LEVEL; k++) if ((v >>> k) & 1) r |= 1n << BigInt(2 * k);
    return r;
  }
  function gather(v) {
    let r = 0;
    for (let k = 0; k < MAX_LEVEL; k++) if ((v >> BigInt(2 * k)) & 1n) r += 2 ** k;
    return r;
  }
  const marker = level => 1n << BigInt(2 * (MAX_LEVEL - level));

  function makeId(face, i, j, level) {
    const scale = 2 ** (MAX_LEVEL - level);
    const pos = (spread(i * scale) << 1n) | spread(j * scale);
    return (BigInt(face) << 61n) | (pos << 1n) | marker(level);
  }
  function splitId(id, level) {
    const scale = 2 ** (MAX_LEVEL - level);
    const pos = (id >> 1n) & ((1n << 60n) - 1n);
    return { face: Number(id >> 61n), i: Math.floor(gather(pos >> 1n) / scale), j: Math.floor(gather(pos) / scale) };
  }

  function fromXyz(p, level) {
    let a = 0;
    if (Math.abs(p[1]) > Math.abs(p[a])) a = 1;
    if (Math.abs(p[2]) > Math.abs(p[a])) a = 2;
    const face = a + (p[a] < 0 ? 3 : 0), m = Math.abs(p[a]), ij = [0, 0];
    for (let k = 0; k < 2; k++) {
      const s = Math.atan(p[(a + 1 + k) % 3] / m) * (4.0 / PI);
      const c = Math.floor((s + 1.0) * 0.5 * CELLS_MAX);
      ij[k] = c <= 0 ? 0 : c >= CELLS_MAX - 1 ? CELLS_MAX - 1 : c;
    }
    const scale = 2 ** (MAX_LEVEL - level);
    return makeId(face, Math.floor(ij[0] / scale), Math.floor(ij[1] / scale), level);
  }
  function faceStToXyz(face, s, t) {
    const a = face % 3, p = [0, 0, 0];
    p[a] = face < 3 ? 1.0 : -1.0;
    p[(a + 1) % 3] = Math.tan(s * (PI / 4.0));
    p[(a + 2) % 3] = Math.tan(t * (PI / 4.0));
    return p;
  }
  const xyzToPoint = p => ({
    lat: Math.atan2(p[2], Math.sqrt(p[0] * p[0] + p[1] * p[1])) * (180.0 / PI),
    lon: Math.atan2(p[1], p[0]) * (180.0 / PI),
  });
  function cellPoint(id, level, fi, fj) {
    const { face, i, j } = splitId(id, level), n = 2 ** level;
    return xyzToPoint(faceStToXyz(face, (i + fi) / n * 2.0 - 1.0, (j + fj) / n * 2.0 - 1.0));
  }

  function level(id) {
    if (typeof id !== 'bigint' || id <= 0n || id > MASK64 || (id >> 61n) > 5n) return -1;
    let tz = 0;
    while (!((id >> BigInt(tz)) & 1n)) tz++;
    if ((tz & 1) || tz > 2 * MAX_LEVEL) return -1;
    return MAX_LEVEL - tz / 2;
  }

  function encode(lat, lon, lvl) {
    if (!(lat >= -90.0 && lat <= 90.0)) return { err: ERR.LAT_RANGE };
    if (!(lon >= -180.0 && lon <= 180.0)) return { err: ERR.LON_RANGE };
    if (!Number.isInteger(lvl) || lvl < 0 || lvl > MAX_LEVEL) return { err: ERR.LEVEL_RANGE };
    if (lon === -180.0) lon = 180.0;
    const la = lat * (PI / 180.0), lo = lon * (PI / 180.0);
    return { err: ERR.OK, id: fromXyz([Math.cos(la) * Math.cos(lo), Math.cos(la) * Math.sin(lo), Math.sin(la)], lvl) };
  }
  function center(id) {
    const l = level(id);
    return l < 0 ? { err: ERR.INVALID_ID } : { err: ERR.OK, point: cellPoint(id, l, 0.5, 0.5) };
  }
  function corners(id) {
    const l = level(id);
    if (l < 0) return { err: ERR.INVALID_ID };
    return { err: ERR.OK, points: [[0, 0], [1, 0], [1, 1], [0, 1]].map(([a, b]) => cellPoint(id, l, a, b)) };
  }
  /* Points along the cell's outline, `steps` per edge: edges are curves on the map */
  function outline(id, steps) {
    const l = level(id);
    if (l < 0) return { err: ERR.INVALID_ID };
    const pts = [];
    const edges = [[0, 0, 1, 0], [1, 0, 1, 1], [1, 1, 0, 1], [0, 1, 0, 0]];
    for (const [a, b, c, d] of edges)
      for (let k = 0; k < steps; k++) pts.push(cellPoint(id, l, a + (c - a) * k / steps, b + (d - b) * k / steps));
    return { err: ERR.OK, points: pts };
  }
  function parent(id, lvl) {
    const own = level(id);
    if (own < 0) return { err: ERR.INVALID_ID };
    if (!Number.isInteger(lvl) || lvl < 0 || lvl > own) return { err: ERR.LEVEL_RANGE };
    const m = marker(lvl);
    return { err: ERR.OK, id: (id & ~(2n * m - 1n) & MASK64) | m };
  }
  function acrossEdge(face, ni, nj, n, lvl) {
    const a = face % 3, positive = face < 3, crossesS = ni < 0 || ni >= n;
    const out = crossesS ? ni : nj, along = crossesS ? nj : ni;
    const k = out < 0 ? -out : out - n + 1;
    const inward = positive ? n - k : k - 1;
    const next = (a + (crossesS ? 1 : 2)) % 3 + (out < 0 ? 3 : 0);
    return crossesS ? makeId(next, along, inward, lvl) : makeId(next, inward, along, lvl);
  }
  function neighbors(id, offset) {
    const l = level(id);
    if (l < 0 || !Number.isInteger(offset) || offset < 0 || offset >= 2 ** l) return { err: ERR.INVALID_ID };
    const { face, i, j } = splitId(id, l), n = 2 ** l, ids = [];
    for (let nj = j - offset; nj <= j + offset; nj++)
      for (let ni = i - offset; ni <= i + offset; ni++) {
        const iIn = ni >= 0 && ni < n, jIn = nj >= 0 && nj < n;
        if (!iIn && !jIn) continue;
        ids.push(iIn && jIn ? makeId(face, ni, nj, l) : acrossEdge(face, ni, nj, n, l));
      }
    return { err: ERR.OK, ids };
  }
  const cellSizeM = lvl => (lvl < 0 || lvl > MAX_LEVEL) ? 0 : EARTH_RADIUS_M * Math.sqrt(2.0 * PI / 3.0) * 2 ** -lvl;
  const formBits = lvl => 2 * lvl + 4;

  function toBytes(id) {
    const l = level(id);
    if (l < 0) return { err: ERR.INVALID_ID };
    const n = Math.floor((formBits(l) + 7) / 8), bytes = [];
    for (let k = 0; k < n; k++) bytes.push(Number((id >> BigInt(56 - 8 * k)) & 0xFFn));
    return { err: ERR.OK, bytes };
  }
  function fromBytes(bytes) {
    if (!Array.isArray(bytes) || bytes.length < 1 || bytes.length > 8) return { err: ERR.INVALID_ID };
    let v = 0n;
    bytes.forEach((b, k) => { v |= BigInt(b & 0xFF) << BigInt(56 - 8 * k); });
    const l = level(v);
    if (l < 0 || Math.floor((formBits(l) + 7) / 8) !== bytes.length) return { err: ERR.INVALID_ID };
    return { err: ERR.OK, id: v };
  }
  function toText(id) {
    const l = level(id);
    if (l < 0) return { err: ERR.INVALID_ID };
    const n = Math.floor((formBits(l) + 4) / 5);
    let s = '';
    for (let k = 0; k < n; k++) {
      const shift = 59 - 5 * k;
      const v = shift >= 0 ? id >> BigInt(shift) : id << BigInt(-shift);
      s += BASE32[Number(v & 31n)];
    }
    return { err: ERR.OK, text: s };
  }
  function fromText(text) {
    if (typeof text !== 'string' || text.length < 1 || text.length > 13) return { err: ERR.INVALID_ID };
    let v = 0n;
    for (let k = 0; k < text.length; k++) {
      const d = BASE32.indexOf(text[k].toUpperCase());
      if (d < 0 || text[k] === '') return { err: ERR.INVALID_ID };
      const shift = 59 - 5 * k;
      if (shift >= 0) v |= BigInt(d) << BigInt(shift);
      else {
        if (d & ((1 << -shift) - 1)) return { err: ERR.INVALID_ID };
        v |= BigInt(d >> -shift);
      }
    }
    const l = level(v);
    if (l < 0 || Math.floor((formBits(l) + 4) / 5) !== text.length) return { err: ERR.INVALID_ID };
    return { err: ERR.OK, id: v };
  }

  root.GARS = { MAX_LEVEL, ERR, encode, level, center, corners, outline, parent, neighbors,
    cellSizeM, toBytes, fromBytes, toText, fromText, face: id => Number(id >> 61n) };
})(typeof window !== 'undefined' ? window : globalThis);
