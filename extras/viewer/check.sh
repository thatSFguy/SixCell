#!/bin/sh
# Check that sixcell.js gives the same results as the C library.
# Needs a C++ compiler and a headless Chromium. Run from anywhere.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
src="$here/../../src"
# Snap-packaged Chromium cannot read /tmp, so work beside this script
work="$here/check-tmp"
rm -rf "$work"
mkdir -p "$work"
trap 'rm -rf "$work"' EXIT

cat > "$work/gen.cpp" <<'EOF'
#include "SixCell.h"
#include <stdio.h>
#include <math.h>
static unsigned long long st = 0x2545F4914F6CDD1DULL;
static double ru(void) { st ^= st << 13; st ^= st >> 7; st ^= st << 17; return (double)(st >> 11) / 9007199254740992.0; }
static void hex(sixcell_id_t id) { printf("'%016llx'", (unsigned long long)id); }
static void one(double lat, double lon, int level, int k) {
    sixcell_id_t id, p; sixcell_point_t c, q[4]; char t[SIXCELL_TEXT_SIZE]; uint8_t b[8]; int n, i;
    printf("%s{lat:%.17g,lon:%.17g,level:%d,id:", k ? "," : "", lat, lon, level);
    sixcell_encode(lat, lon, level, &id); hex(id);
    sixcell_to_text(id, t, sizeof t); printf(",text:'%s',bytes:[", t);
    sixcell_to_bytes(id, b, 8, &n); for (i = 0; i < n; i++) printf("%s%d", i ? "," : "", b[i]);
    sixcell_center(id, &c); printf("],center:[%.17g,%.17g],corners:[", c.lat, c.lon);
    sixcell_corners(id, q); for (i = 0; i < 4; i++) printf("%s%.17g,%.17g", i ? "," : "", q[i].lat, q[i].lon);
    int pl = (int)(ru() * (level + 1)); sixcell_parent(id, pl, &p); printf("],plevel:%d,parent:", pl); hex(p);
    int off = level == 0 ? 0 : 1 + (k % 2) * (level > 1); sixcell_id_t nb[25];
    sixcell_neighbors(id, off, nb, 25, &n); printf(",offset:%d,neighbors:[", off);
    for (i = 0; i < n; i++) { if (i) printf(","); hex(nb[i]); }
    printf("],size:%.17g}\n", sixcell_cell_size_m(level));
}
int main(void) {
    int k = 0;
    printf("window.VECTORS=[");
    double fixed[][2] = {{0,0},{90,0},{-90,0},{0,180},{0,-180},{10,180},{10,-180},{45,45},{-45,-135},{35.264389682754654,45}};
    for (unsigned f = 0; f < sizeof fixed / sizeof fixed[0]; f++)
        for (int level = 0; level <= SIXCELL_MAX_LEVEL; level += 3) one(fixed[f][0], fixed[f][1], level, k++);
    for (int n = 0; n < 20000; n++) one(asin(ru() * 2 - 1) * 180 / M_PI, ru() * 360 - 180, n % 31, k++);
    printf("];\nwindow.BAD_TEXT=[");
    const char *bad[] = {"", "Z0", "71RH3NB72C0", "71RH3NB72I", "71RH3NB7287VZ", "71RH3NB7287VY0", "71rh3nb72c"};
    for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        sixcell_id_t id = 0; int err = sixcell_from_text(bad[i], &id);
        printf("%s{text:'%s',ok:%d,id:", i ? "," : "", bad[i], err == SIXCELL_OK); hex(id); printf("}");
    }
    printf("];\n");
    return 0;
}
EOF
c++ -O1 -I"$src" "$work/gen.cpp" "$src/SixCell.cpp" -o "$work/gen" -lm
"$work/gen" > "$work/vectors.js"

cat > "$work/check.html" <<'EOF'
<!DOCTYPE html><html><body><pre id="out">running</pre>
<script src="../sixcell.js"></script><script src="vectors.js"></script>
<script>
{
  const G = window.SixCell, bad = [], near = (a, b) => Math.abs(a - b) < 1e-9;
  const big = h => BigInt('0x' + h), same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
  let checks = 0;
  const check = (ok, what) => { checks++; if (!ok && bad.length < 20) bad.push(what); };
  for (const v of VECTORS) {
    const tag = v.lat + ',' + v.lon + ' L' + v.level;
    const e = G.encode(v.lat, v.lon, v.level), id = big(v.id);
    check(e.id === id, tag + ' id ' + (e.id || 0n).toString(16) + ' want ' + v.id);
    check(G.level(id) === v.level, tag + ' level');
    check(G.toText(id).text === v.text, tag + ' text');
    check(same(G.toBytes(id).bytes, v.bytes), tag + ' bytes');
    check(G.fromText(v.text).id === id && G.fromBytes(v.bytes).id === id, tag + ' read back');
    const c = G.center(id).point;
    check(near(c.lat, v.center[0]) && near(c.lon, v.center[1]), tag + ' center');
    G.corners(id).points.forEach((p, k) => check(near(p.lat, v.corners[2 * k]) && near(p.lon, v.corners[2 * k + 1]), tag + ' corner ' + k));
    check(G.parent(id, v.plevel).id === big(v.parent), tag + ' parent');
    check(same(G.neighbors(id, v.offset).ids.map(x => x.toString(16).padStart(16, '0')), v.neighbors), tag + ' neighbors');
    check(Math.abs(G.cellSizeM(v.level) / v.size - 1) < 1e-12, tag + ' size');
  }
  for (const b of BAD_TEXT) {
    const r = G.fromText(b.text);
    check((r.err === G.ERR.OK) === !!b.ok && (!b.ok || r.id === big(b.id)), 'text "' + b.text + '"');
  }
  document.getElementById('out').textContent = 'RESULT ' + checks + ' checks, ' + bad.length + ' failures\n' + bad.join('\n');
}
</script></body></html>
EOF

browser=$(command -v chromium || command -v chromium-browser || command -v google-chrome)
"$browser" --headless --disable-gpu --allow-file-access-from-files --virtual-time-budget=60000 \
    --dump-dom "file://$work/check.html" 2>/dev/null |
    sed -n '/<pre id="out">/,/<\/pre>/p' | sed 's/.*<pre id="out">//; s/<\/pre>.*//'
