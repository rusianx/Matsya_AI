/**
 * What changes when local_api_server.js runs on a public host (MATSYA_HOSTED=1):
 *  - it also serves the built website (frontend/dist), so the site and the API share one address;
 *  - the community network is read only: accounts and photos would be lost at every restart of a free
 *    host, and the development admin password is in the source code;
 *  - no secrets are needed, because nothing can be written.
 */
const fs = require('fs');
const path = require('path');

const HOSTED = process.env.MATSYA_HOSTED === '1';
const DIST = path.join(__dirname, '..', '..', 'frontend', 'dist');
const MAX_BODY_BYTES = 2 * 1024 * 1024;
const TYPES = {
  '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8', '.svg': 'image/svg+xml',
  '.png': 'image/png', '.jpg': 'image/jpeg', '.webp': 'image/webp', '.ico': 'image/x-icon', '.woff2': 'font/woff2', '.json': 'application/json',
  '.webmanifest': 'application/manifest+json', '.txt': 'text/plain; charset=utf-8', '.map': 'application/json',
};

/** Serves one file of the website. Returns false for API addresses. */
function serveSite(req, res, url) {
  if (url.pathname.startsWith('/api/')) return false;
  if (req.method !== 'GET' && req.method !== 'HEAD') {
    res.writeHead(405, { Allow: 'GET, HEAD' });
    res.end();
    return true;
  }
  let name;
  try { name = decodeURIComponent(url.pathname); } catch { name = '/'; }
  let file = path.resolve(DIST, `.${path.posix.normalize(`/${name.replace(/\\/g, '/')}`)}`);
  const inside = file === DIST || file.startsWith(DIST + path.sep);
  if (!inside || !fs.existsSync(file) || !fs.statSync(file).isFile()) {
    if (path.extname(name)) { res.writeHead(404, { 'Content-Type': 'text/plain' }); res.end('Not found'); return true; }
    file = path.join(DIST, 'index.html'); // the website handles its own pages
  }
  if (!fs.existsSync(file)) { res.writeHead(503, { 'Content-Type': 'text/plain' }); res.end('Website not built: run npm run build in frontend/'); return true; }
  const body = fs.readFileSync(file);
  res.writeHead(200, {
    'Content-Type': TYPES[path.extname(file).toLowerCase()] || 'application/octet-stream',
    'Content-Length': body.length,
    // file names in /assets change with their content; everything else must be checked again
    'Cache-Control': url.pathname.startsWith('/assets/') ? 'public, max-age=31536000, immutable' : 'no-cache',
  });
  res.end(req.method === 'HEAD' ? undefined : body);
  return true;
}

const COMMUNITY_READ = new Set(['/api/v1/community/species', '/api/v1/community/map/aggregated']);
/** Answers every community request that would write or sign in. Returns false when the request may go on. */
function closeCommunity(req, res, url) {
  const p = url.pathname;
  if (!p.startsWith('/api/v1/community') && !p.startsWith('/api/v1/admin')) return false;
  if (req.method === 'GET' && COMMUNITY_READ.has(p)) return false;
  res.writeHead(503, { 'Content-Type': 'application/json' });
  res.end(JSON.stringify({ detail: 'Community accounts are not available on this hosted demonstration.' }));
  return true;
}

/** The JSON body of a request. Throws { status } for a body that is too big or not JSON. */
async function readJson(req) {
  let size = 0;
  const parts = [];
  for await (const chunk of req) {
    size += chunk.length;
    if (size > MAX_BODY_BYTES) throw Object.assign(new Error('Request too large'), { status: 413 });
    parts.push(chunk);
  }
  let body;
  try { body = JSON.parse(Buffer.concat(parts).toString('utf8') || '{}'); } catch { throw Object.assign(new Error('Request is not valid JSON'), { status: 400 }); }
  if (body === null || typeof body !== 'object' || Array.isArray(body)) throw Object.assign(new Error('Request must be a JSON object'), { status: 400 });
  return body;
}

module.exports = { HOSTED, serveSite, closeCommunity, readJson };
