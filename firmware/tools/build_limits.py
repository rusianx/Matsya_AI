"""Maritime boundaries and special zones for the plotter.

    python firmware/tools/build_limits.py                 tools/data/limits.json -> src/plotter/gen_limits.cpp
                                                          and backend/static/offline/maritime-limits.bin (what the device downloads)
    python firmware/tools/build_limits.py --extract DIR   source files in DIR -> tools/data/limits.json, then the same

No coordinate here is typed by hand except the ten corners printed in the Malvan notification. Sources:
  lines.json  Marine Regions WFS, layer eez_boundaries (v12, 2023), bbox 64,4,82,26
  t12.json    Marine Regions WFS, layer eez_12nm (v4, 2023), mrgid_ter1=2128 (India)
  t24.json    Marine Regions WFS, layer eez_24nm (v4, 2023), mrgid_ter1=2128
              https://geo.vliz.be/geoserver/MarineRegions/wfs  (c) Flanders Marine Institute, CC BY 4.0.
              https://doi.org/10.14284/632, /633. Calculated lines: not official, no legal value, not for navigation.
  thane.json  corner lists A (sanctuary) and B (eco-sensitive zone) of Gazette of India S.O. 4293(E), 14 October 2021
              https://moef.gov.in/uploads/2020/08/thane-creek.pdf (read with pymupdf)
  Malvan      Government of Maharashtra notification, 13 April 1987 (copy published by ICSF)
Retrieval date: RETRIEVED below. Change it when the sources are fetched again.
"""
import argparse, calendar, json, math, struct, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent
DATA = ROOT / "data/limits.json"
RETRIEVED = "2026-12-20"
KINDS = ["INTL", "EEZ", "CZ24", "TS12", "CORE", "SANCT", "BUFFER", "ESZ"]  # same order as LimitKind in limits.h
RULES = ["NONE", "PERMIT", "NO_TRAWL"]
WIN = (13.0, 24.6, 63.5, 77.0)        # lat, lat, lon, lon: the part of the sea the national lines are kept for
ZONES_IN = (15.4, 20.4, 71.0, 74.8)   # zones were looked up for the Maharashtra chart only


def epoch(day):
    y, m, d = map(int, day.split("-"))
    return calendar.timegm((y, m, d, 0, 0, 0))


def metres(p, o):
    return (p[0] - o[0]) * 110570, (p[1] - o[1]) * 111320 * math.cos(math.radians(o[0]))


def simplify(pts, tol):
    """Douglas-Peucker: no point moves more than tol metres off the line."""
    keep, todo = {0, len(pts) - 1}, [(0, len(pts) - 1)]
    while todo:
        a, b = todo.pop()
        bx, by = metres(pts[b], pts[a]); L = bx * bx + by * by
        far, at = 0, None
        for i in range(a + 1, b):
            x, y = metres(pts[i], pts[a])
            t = max(0, min(1, (x * bx + y * by) / L)) if L else 0
            d = math.hypot(x - t * bx, y - t * by)
            if d > far: far, at = d, i
        if far > tol: keep.add(at); todo += [(a, at), (at, b)]
    return [pts[i] for i in sorted(keep)]


def simplify_ring(p, tol):
    if p[0] == p[-1]: p = p[:-1]
    k = max(range(len(p)), key=lambda i: math.hypot(*metres(p[i], p[0])))
    return simplify(p[:k + 1], tol)[:-1] + simplify(p[k:] + p[:1], tol)[:-1]


def rings(f):
    g = json.loads(Path(f).read_text("utf-8"))["features"][0]["geometry"]
    return [[(q[1], q[0]) for q in r] for p in g["coordinates"] for r in p]


def line(features, name):
    for f in features:
        if f["properties"]["line_name"] == name:
            g = f["geometry"]; c = g["coordinates"]
            parts = [[(q[1], q[0]) for q in l] for l in (c if g["type"] == "MultiLineString" else [c])]
            return parts
    raise KeyError(name)


def join(parts):
    """Puts the pieces of one line end to end."""
    parts = sorted(parts, key=len, reverse=True)
    out = list(parts.pop(0))
    while parts:
        def gap(l): return min((math.dist(out[-1], l[0]), 0), (math.dist(out[-1], l[-1]), 1), (math.dist(out[0], l[-1]), 2), (math.dist(out[0], l[0]), 3))
        i = min(range(len(parts)), key=lambda k: gap(parts[k])[0])
        d, how = gap(parts[i]); l = parts.pop(i)
        if d > 0.02: print(f"  left out a piece of {len(l)} points, {d:.2f} degrees away"); continue
        out = out + l if how == 0 else out + l[::-1] if how == 1 else l + out if how == 2 else l[::-1] + out
    return out


def shared(outer, inner):
    """The longest run of ring points in `outer` that are also points of `inner`, inside the window."""
    key = lambda p: (round(p[0], 6), round(p[1], 6))
    have = {key(p) for r in inner for p in r}
    best = []
    for r in outer:
        ok = [key(p) in have and WIN[0] <= p[0] <= WIN[1] and p[1] < 74.9 for p in r]
        best = max([best] + runs(r, ok), key=len)
    return best


def runs(r, ok, bridge=3):
    """Runs of True around a closed ring, over gaps of up to `bridge` points."""
    n, out, cur, miss = len(r) - 1, [], [], []
    start = next((i for i in range(n) if not any(ok[(i + k) % n] for k in range(bridge + 1))), 0)
    for k in range(n + 1):
        i = (start + k) % n
        if ok[i]: cur += miss + [r[i]]; miss = []
        elif cur:
            miss.append(r[i])
            if len(miss) > bridge: out.append(cur); cur, miss = [], []
    return out + [cur] if cur else out


def extract(d):
    f = json.loads((d / "lines.json").read_text("utf-8"))["features"]
    t12, t24 = rings(d / "t12.json"), rings(d / "t24.json")
    north = lambda l: l if l[0][0] > l[-1][0] else l[::-1]  # from north to south
    inwin = lambda l: [p for p in l if WIN[0] <= p[0] <= WIN[1] and WIN[2] <= p[1] <= WIN[3]]

    med = north(join(line(f, "Pakistan - India")))
    eez = north(inwin(max(line(f, "India 200 NM"), key=lambda l: sum(WIN[0] <= p[0] for p in l if p[1] < 75))))
    pak = inwin(line(f, "Pakistan 200 NM")[0])
    if math.dist(pak[0], med[-1]) > math.dist(pak[-1], med[-1]): pak = pak[::-1]
    ts = north(shared(t12, t24))
    edge12 = {(round(p[0], 6), round(p[1], 6)) for r in t12 for p in r}
    medset = {(round(p[0], 4), round(p[1], 4)) for p in med}
    cz = []
    for r in t24:  # the outer edge: not touching the 12 NM sea, not the line with Pakistan
        ok = [(round(p[0], 6), round(p[1], 6)) not in edge12 and (round(p[0], 4), round(p[1], 4)) not in medset and WIN[0] <= p[0] and p[1] < 74.9 for p in r]
        cz = max([cz] + runs(r, ok), key=len)
    cz = north(cz)
    for n, l in (("median", med), ("200 NM", eez), ("Pakistan 200 NM", pak), ("12 NM", ts), ("24 NM", cz)):
        print(f"{n}: {len(l)} points, {l[0]} .. {l[-1]}, longest step {max(math.hypot(*metres(a, b)) for a, b in zip(l, l[1:])) / 1000:.1f} km")

    vliz, no = "Marine Regions (VLIZ) v12, 2023", "2023-10-25"
    out = []
    def add(kind, name, src, date, rule, official, real, close=()):
        out.append(dict(kind=kind, name=name, src=src, date=date, rule=rule, official=official, real=len(real),
                        pts=[[round(a, 6), round(b, 6)] for a, b in list(real) + list(close)]))
    # `real` points are the border. `close` points only complete the area, across land or far away: never drawn or measured.
    far = (WIN[1] + 1, WIN[3] + 1)
    m = simplify(med, 100)
    add("INTL", "India-Pakistan", "Marine Regions (VLIZ), median", no, "NONE", False, m,
        simplify(pak, 2000) + [(pak[-1][0], WIN[2]), (27.0, WIN[2]), (27.0, m[0][1])])
    e = simplify(eez, 300)
    add("EEZ", "India 200 NM", vliz, no, "NONE", False, e, [(WIN[0], far[1]), far, (far[0], e[0][1])])
    for k, n, l in (("CZ24", "India 24 NM", cz), ("TS12", "India 12 NM", ts)):
        l = simplify(l, 100)
        add(k, n, "Marine Regions (VLIZ) v4, 2023", no, "NONE", False, l, [(l[-1][0], far[1]), far, (far[0], l[0][1])])
    mal = lambda *v: [(16 + a / 60, 73 + b / 60) for a, b in v]
    src = "Govt of Maharashtra, 13 Apr 1987"
    # Corners as printed. In the printed order the core crosses itself; going round them in a circle, as OpenStreetMap also does, it does not.
    core = mal((2.7, 28.25), (2.9, 27.7), (2.7, 27.0), (2.0, 25.0), (2.0, 27.0))
    buf = mal((2.0, 29.25), (1.0, 28.25), (1.0, 26.0), (3.95, 27.0), (3.95, 27.9))
    add("CORE", "Malvan core zone", src, "1987-04-13", "PERMIT", True, core)
    add("BUFFER", "Malvan buffer zone", src, "1987-04-13", "PERMIT", True, buf)
    th = json.loads((d / "thane.json").read_text())
    g = "Gazette S.O. 4293(E), 14 Oct 2021"
    add("SANCT", "Thane Creek sanctuary", g, "2021-10-14", "PERMIT", True, simplify_ring([tuple(p) for p in th["A"]], 8))
    add("ESZ", "Thane Creek eco zone", g, "2021-10-14", "NO_TRAWL", True, simplify_ring([tuple(p) for p in th["B"]], 15))
    return dict(retrieved=RETRIEVED, window=WIN, zones=ZONES_IN, areas=out)


AREA = struct.Struct("<BBBBHHHH4iI32s40s")
HEAD = struct.Struct("<4sHHI8iHH")


def pack(d):
    pts, recs = [], []
    u = lambda v: round(v * 1e6)
    for a in d["areas"]:
        p = [(u(q[0]), u(q[1])) for q in a["pts"]]; la, lo = [q[0] for q in p], [q[1] for q in p]
        ring = a["real"] == len(p)
        assert len(a["name"]) < 32 and len(a["src"]) < 40 and len(p) >= 3
        recs.append(AREA.pack(KINDS.index(a["kind"]), RULES.index(a["rule"]), int(a["official"]), int(ring), len(pts), len(p), a["real"], 0,
                              min(la), max(la), min(lo), max(lo), epoch(a["date"]), a["name"].encode(), a["src"].encode()))
        pts += p
    b = HEAD.pack(b"MLM1", 1, HEAD.size, epoch(d["retrieved"]), *[u(v) for v in d["window"] + d["zones"]], len(recs), len(pts))
    b += b"".join(recs) + b"".join(struct.pack("<2i", *p) for p in pts)
    return b + struct.pack("<I", zlib.crc32(b))


def main():
    ap = argparse.ArgumentParser(); ap.add_argument("--extract", type=Path); a = ap.parse_args()
    if a.extract:
        d = extract(a.extract)
        DATA.write_text(json.dumps(d, separators=(",", ":")).replace('{"kind"', '\n{"kind"') + "\n", "utf-8")
    d = json.loads(DATA.read_text("utf-8"))
    b = pack(d)
    for k in d["areas"]: print(f"  {k['kind']:7}{k['name']:24}{len(k['pts']):5} points  {k['src']}")
    words = struct.unpack(f"<{len(b) // 4}I", b)
    c = "// GENERATED by tools/build_limits.py - do not edit. The sources are listed there.\n#include \"limits.h\"\nnamespace mui {\n"
    c += f"extern const uint32_t kLimitsWords[{len(words)}] = {{\n" + ",\n".join(",".join(f"{w}u" for w in words[i:i + 12]) for i in range(0, len(words), 12)) + "\n};\n"
    c += f"extern const uint32_t kLimitsBytes = {len(b)};\n}}  // namespace mui\n"
    (ROOT.parent / "src/plotter/gen_limits.cpp").write_text(c, "utf-8")
    (ROOT.parents[1] / "backend/static/offline/maritime-limits.bin").write_bytes(b)
    print(f"{len(b)} bytes")


main()
