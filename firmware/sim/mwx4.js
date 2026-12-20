// Builds the "MWX4" weather file in JavaScript: used by the browser simulator and by
// scripts/dev-server. Same layout as backend/app/services/marine_weather_pack.py.
(function (root) {
  const HOURS = 72, PAST = 24, NA = -32768;
  const DISTRICTS = [
    { district: 'Palghar', latitude: 19.7, longitude: 72.55 }, { district: 'Mumbai', latitude: 18.98, longitude: 72.68 },
    { district: 'Raigad', latitude: 18.46, longitude: 72.76 }, { district: 'Ratnagiri', latitude: 17.25, longitude: 73.05 },
    { district: 'Sindhudurg', latitude: 16.0, longitude: 73.32 }];
  const VARS = [
    ['air', 'temperature_2m', 10], ['air', 'relative_humidity_2m', 1], ['air', 'pressure_msl', 10], ['air', 'visibility', 0.01],
    ['air', 'precipitation', 10], ['air', 'weather_code', 1], ['air', 'cloud_cover', 1], ['air', 'uv_index', 10],
    ['air', 'wind_speed_10m', 10], ['air', 'wind_gusts_10m', 10], ['air', 'wind_direction_10m', 1],
    ['marine', 'wave_height', 100], ['marine', 'wave_period', 10], ['marine', 'wave_direction', 1],
    ['marine', 'swell_wave_height', 100], ['marine', 'swell_wave_period', 10], ['marine', 'swell_wave_direction', 1],
    ['marine', 'ocean_current_velocity', 100 / 1.852], ['marine', 'ocean_current_direction', 1],
    ['marine', 'sea_surface_temperature', 10], ['marine', 'sea_level_height_msl', 100]];
  const HEADER = 116 + 20 * DISTRICTS.length, SIZE = HEADER + DISTRICTS.length * VARS.length * HOURS * 2 + 4;

  function crc32(b) {
    let c = ~0;
    for (const x of b) { c ^= x; for (let i = 0; i < 8; i++) c = (c >>> 1) ^ (0xEDB88320 & -(c & 1)); }
    return ~c >>> 0;
  }
  // air, marine: arrays of Open-Meteo answers with unix times, or null when that fetch failed
  function build({ points = DISTRICTS, air, marine, now, warn = 0, warnUntil = 0, warnText = '', warnSource = '' }) {
    const b = new Uint8Array(SIZE), v = new DataView(b.buffer), t0 = Math.floor(now / 3600) * 3600 - PAST * 3600;
    const text = (o, s, n) => { for (let i = 0; i < Math.min(s.length, n - 1); i++) b[o + i] = s.charCodeAt(i) & 127; };
    text(0, 'MWX4', 5);
    v.setUint16(4, 1, true); v.setUint16(6, HEADER, true); v.setUint32(8, t0, true); v.setUint32(12, now, true);
    v.setUint16(16, HOURS, true); v.setUint16(18, VARS.length, true); v.setUint16(20, points.length, true);
    b[22] = warn; b[23] = (marine ? 1 : 0) | (air ? 2 : 0);
    v.setUint32(24, warnUntil, true); text(28, warnText, 64); text(92, warnSource, 24);
    let o = 116;
    for (const p of points) { text(o, p.district, 12); v.setFloat32(o + 12, p.latitude, true); v.setFloat32(o + 16, p.longitude, true); o += 20; }
    for (let i = 0; i < points.length; i++) for (const [src, name, scale] of VARS) {
      const h = ((src === 'air' ? air : marine)?.[i]?.hourly) || {}, row = new Array(HOURS).fill(NA);
      (h.time || []).forEach((t, k) => {
        const at = (t - t0) / 3600, x = h[name]?.[k];
        if (Number.isInteger(at) && at >= 0 && at < HOURS && typeof x === 'number' && Math.abs(x * scale) < 32767) row[at] = Math.round(x * scale);
      });
      for (const x of row) { v.setInt16(o, x, true); o += 2; }
    }
    v.setUint32(o, crc32(b.subarray(0, o)), true);
    return b;
  }
  async function fetchHourly(points = DISTRICTS) {
    const get = async (src, url) => {
      const q = new URLSearchParams({
        latitude: points.map(p => p.latitude).join(), longitude: points.map(p => p.longitude).join(),
        hourly: VARS.filter(x => x[0] === src).map(x => x[1]).join(), past_hours: PAST, forecast_hours: HOURS - PAST, timeformat: 'unixtime', timezone: 'UTC' });
      if (src === 'air') q.set('wind_speed_unit', 'kn');
      try {
        const r = await fetch(url + '?' + q);
        const j = await r.json(), a = Array.isArray(j) ? j : [j];
        return r.ok && a.length === points.length ? a : null;
      } catch { return null; }
    };
    const [air, marine] = await Promise.all([get('air', 'https://api.open-meteo.com/v1/forecast'), get('marine', 'https://marine-api.open-meteo.com/v1/marine')]);
    return { air, marine };
  }
  const api = { HOURS, PAST, NA, VARS, DISTRICTS, HEADER, SIZE, build, fetchHourly };
  if (typeof module !== 'undefined') module.exports = api; else root.MWX4 = api;
})(typeof self !== 'undefined' ? self : this);
