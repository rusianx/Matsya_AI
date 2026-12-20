"""Spot depths for the chart from data/gfw_bulk/bathymetry.zip (GEBCO, 30 arc-second grid; NOT for navigation).

    pip install rasterio && python firmware/tools/extract_soundings.py   -> tools/data/soundings.json

Each number is the grid value at that point, in whole metres. Nothing is interpolated or smoothed.
level: 0 = shown when zoomed out, 3 = only when zoomed in.
"""
import base64, json, struct
from pathlib import Path
import numpy as np, rasterio
from rasterio.windows import from_bounds

ROOT = Path(__file__).resolve().parent
ZIP = ROOT.parents[1] / "data/gfw_bulk/bathymetry.zip"
STEP = 0.04
C = json.loads((ROOT / "data/chart.json").read_text("utf-8"))["land"]
v = struct.unpack(f"<{sum(C['n']) * 2}H", base64.b64decode(C["b"]))
rings, i = [], 0
for n in C["n"]:
    r = np.array(v[i * 2:(i + n) * 2], float).reshape(-1, 2) / 65535 * [5, 4] + [15.4, 70.9]; i += n
    r[r[:, 1] > 74.8, 1] = 90; rings.append(r)


def land(la, lo):
    c = False
    for r in rings:
        a, b = r, np.roll(r, 1, 0)
        k = (a[:, 0] > la) != (b[:, 0] > la)
        x = (b[k, 1] - a[k, 1]) * (la - a[k, 0]) / (b[k, 0] - a[k, 0]) + a[k, 1]
        c ^= bool((lo < x).sum() & 1)
    return c


with rasterio.open(f"zip://{ZIP.as_posix()}!bathymetry.tif") as ds:
    win = from_bounds(70.9, 15.4, 74.2, 20.4, ds.transform)
    z = ds.read(1, window=win); tr = ds.window_transform(win)
out = []
for a in range(int(5 / STEP)):
    for o in range(int(3.3 / STEP)):
        la, lo = 15.42 + a * STEP, 70.92 + (o + (a & 1) * 0.5) * STEP
        col, row = ~tr * (lo, la)
        d = -float(z[min(int(row), z.shape[0] - 1), min(int(col), z.shape[1] - 1)])
        if d < 1 or d > 3000 or land(la, lo): continue
        lv = 0 if a % 8 == 0 and o % 8 == 0 else 1 if a % 4 == 0 and o % 4 == 0 else 2 if a % 2 == 0 and o % 2 == 0 else 3
        out.append([round(la, 4), round(lo, 4), round(d), lv])
(ROOT / "data/soundings.json").write_text(json.dumps(out, separators=(",", ":")))
print(len(out), "soundings", [sum(1 for s in out if s[3] == k) for k in range(4)], "depth", min(s[2] for s in out), max(s[2] for s in out))
for n, la, lo in [("off Mumbai", 18.9, 72.6), ("off Alibag", 18.62, 72.75), ("shelf", 18.5, 71.5), ("off Ratnagiri", 17, 73.1)]:
    s = min(out, key=lambda s: (s[0] - la) ** 2 + (s[1] - lo) ** 2); print(n, s)
