// Chlorophyll-a for the model's 0.25 degree squares, from the satellite raster that
// acquire_maharashtra_ocean_data.mjs saves as chlorophyll-latest.png. The raster is lossless and its
// colours are a fixed log10 scale, so each pixel gives back its value (about 1 % steps, capped at 10).
// A square gets the median of its valid pixels, or no value when clouds and land leave fewer than MIN_PIXELS.
//   node data_pipeline/oceanography/chlorophyll_points.mjs     -> backend/static/offline/chlorophyll-points.json
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath, pathToFileURL } from 'node:url';

export const CHL_PALETTE = [
  [0.0, 12, 44, 132],
  [0.25, 34, 94, 168],
  [0.5, 29, 145, 192],
  [0.72, 65, 182, 196],
  [0.88, 127, 205, 187],
  [1.0, 237, 248, 177],
];
const MIN_PIXELS = 5;

function readPng(buf) {  // only what encodePngRgba writes: RGBA, 8 bit, no filter
  let at = 8, w = 0, h = 0;
  const idat = [];
  while (at < buf.length) {
    const n = buf.readUInt32BE(at), type = buf.toString('latin1', at + 4, at + 8), d = buf.subarray(at + 8, at + 8 + n);
    if (type === 'IHDR') { w = d.readUInt32BE(0); h = d.readUInt32BE(4); if (d[8] !== 8 || d[9] !== 6) throw new Error('unexpected PNG format'); }
    if (type === 'IDAT') idat.push(d);
    at += 12 + n;
  }
  const raw = zlib.inflateSync(Buffer.concat(idat));
  for (let y = 0; y < h; y++) if (raw[y * (w * 4 + 1)] !== 0) throw new Error('unexpected PNG filter');
  return { w, h, px: (x, y) => { const p = y * (w * 4 + 1) + 1 + x * 4; return raw.subarray(p, p + 4); } };
}

// value -> colour is continuous and never repeats, so the nearest colour on it gives the value back
export function valueOf([r, g, b]) {
  let best = Infinity, t = 0;
  for (let i = 1; i < CHL_PALETTE.length; i++) {
    const [t0, ...a] = CHL_PALETTE[i - 1], [t1, ...c] = CHL_PALETTE[i];
    const d = c.map((v, k) => v - a[k]), q = [r - a[0], g - a[1], b - a[2]];
    const f = Math.max(0, Math.min(1, (q[0] * d[0] + q[1] * d[1] + q[2] * d[2]) / (d[0] ** 2 + d[1] ** 2 + d[2] ** 2)));
    const e = q.reduce((s, v, k) => s + (v - f * d[k]) ** 2, 0);
    if (e < best) { best = e; t = t0 + f * (t1 - t0); }
  }
  if (best > 9) throw new Error(`colour ${r},${g},${b} is not on the scale`);
  return 10 ** (Math.log10(0.05) + t * (1 - Math.log10(0.05)));
}

export function writeChlorophyllPoints(dir) {
  const meta = JSON.parse(fs.readFileSync(path.join(dir, 'chlorophyll-latest.json'), 'utf8'));
  const { w, h, px } = readPng(fs.readFileSync(path.join(dir, 'chlorophyll-latest.png')));
  const { min_lat, max_lat, min_lon, max_lon } = meta.bbox;
  const squares = new Map();
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    const p = px(x, y);
    if (!p[3]) continue;  // cloud or land
    const lat = max_lat - y * (max_lat - min_lat) / (h - 1), lon = min_lon + x * (max_lon - min_lon) / (w - 1);
    const key = `${Math.floor(lat * 4) / 4 + 0.125},${Math.floor(lon * 4) / 4 + 0.125}`;
    if (!squares.has(key)) squares.set(key, []);
    squares.get(key).push(valueOf(p));
  }
  const points = {};
  for (const [k, v] of squares) if (v.length >= MIN_PIXELS) { v.sort((a, b) => a - b); points[k] = Number(v[v.length >> 1].toFixed(2)); }
  const out = { units: meta.units, source: meta.source, dataset_id: meta.dataset_id, observation_timestamp: meta.observation_timestamp,
    method: 'median of the satellite pixels in each 0.25 degree square; 10 means 10 or more', points };
  fs.writeFileSync(path.join(dir, 'chlorophyll-points.json'), JSON.stringify(out));
  return out;
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  const dir = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', '..', 'backend', 'static', 'offline');
  const out = writeChlorophyllPoints(dir), v = Object.values(out.points);
  console.log(`${v.length} squares, ${Math.min(...v)} to ${Math.max(...v)} ${out.units}, observed ${out.observation_timestamp}`);
}
