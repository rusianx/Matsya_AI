#include "gfx.h"
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace mui {

int gTextOverflows = 0;
char gTextOverflowLast[64] = "";
static bool sMarathi = false;
static uint32_t sBits[STRIP_H][SCR_W / 32 + 1];
void setMarathi(bool on) { sMarathi = on; }
bool isMarathi() { return sMarathi; }

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }
static inline float fmin2(float a, float b) { return a < b ? a : b; }
static inline float fmax2(float a, float b) { return a > b ? a : b; }
static inline int ifloor(float v) { int i = (int)v; return i > v ? i - 1 : i; }

static inline Color mix(Color bg, Color fg, int a) {  // a 0..32
  const uint32_t m = 0x07E0F81Fu;
  uint32_t b = (bg | ((uint32_t)bg << 16)) & m, f = (fg | ((uint32_t)fg << 16)) & m;
  b = (b + (((f - b) * (uint32_t)a) >> 5)) & m;
  return (Color)(b | (b >> 16));
}

// ---------------------------------------------------------------- Line
Line& Line::add(Tx t) {
  if (n_ < 8) { seg_[n_].tx = (int16_t)t; seg_[n_].at = 0; n_++; }
  return *this;
}
Line& Line::add(const char* s) { return fmt("%s", s); }
Line& Line::add(const Line& l) {
  for (int i = 0; i < l.n_; i++) if (l.seg_[i].tx >= 0) add((Tx)l.seg_[i].tx); else add(l.buf_ + l.seg_[i].at);
  return *this;
}
Line& Line::fmt(const char* f, ...) {
  if (n_ >= 8 || used_ + 2 > (int)sizeof buf_) return *this;
  va_list ap;
  va_start(ap, f);
  const int room = (int)sizeof buf_ - used_;
  int w = vsnprintf(buf_ + used_, room, f, ap);
  va_end(ap);
  if (w < 0) return *this;
  seg_[n_].tx = -1; seg_[n_].at = used_; n_++;
  used_ = (uint8_t)(used_ + imin(w, room - 1) + 1);
  return *this;
}
int Line::width(FontId f) const {
  Canvas c(nullptr, 0, 0);
  return c.run(0, 0, f, 0, *this, 0, 1 << 20, false);
}

// ---------------------------------------------------------------- basics
void Canvas::clip(int x, int y, int w, int h) {
  cx0_ = imax(0, x); cx1_ = imin(SCR_W, x + w);
  cy0_ = imax(y0_, y); cy1_ = imin(y0_ + h_, y + h);
}
inline void Canvas::px(int x, int y, Color c, int a) {
  if (a <= 0 || x < cx0_ || x >= cx1_ || y < cy0_ || y >= cy1_) return;
  Color* p = buf_ + (y - y0_) * SCR_W + x;
  *p = a >= 32 ? c : mix(*p, c, a);
}
void Canvas::rect(int x, int y, int w, int h, Color c) {
  const int x0 = imax(x, cx0_), x1 = imin(x + w, cx1_), y1 = imin(y + h, cy1_);
  for (int r = imax(y, cy0_); r < y1; r++) {
    Color* p = buf_ + (r - y0_) * SCR_W;
    for (int i = x0; i < x1; i++) p[i] = c;
  }
}
void Canvas::blend(int x, int y, int w, int h, Color c, uint8_t a) {
  const int x0 = imax(x, cx0_), x1 = imin(x + w, cx1_), y1 = imin(y + h, cy1_);
  for (int r = imax(y, cy0_); r < y1; r++) {
    Color* p = buf_ + (r - y0_) * SCR_W;
    for (int i = x0; i < x1; i++) p[i] = mix(p[i], c, a);
  }
}
static float roundDist(float px, float py, float x, float y, float w, float h, float r) {
  const float qx = fabsf(px - (x + w / 2)) - (w / 2 - r), qy = fabsf(py - (y + h / 2)) - (h / 2 - r);
  const float ax = fmax2(qx, 0), ay = fmax2(qy, 0);
  return sqrtf(ax * ax + ay * ay) + fmin2(fmax2(qx, qy), 0) - r;
}
void Canvas::round(int x, int y, int w, int h, float r, Color c) {
  const int R = (int)ceilf(r);
  rect(x + R, y, w - 2 * R, h, c);
  rect(x, y + R, R, h - 2 * R, c);
  rect(x + w - R, y + R, R, h - 2 * R, c);
  for (int j = 0; j < R; j++) for (int i = 0; i < R; i++) {
    const int a = (int)((0.5f - roundDist(x + i + 0.5f, y + j + 0.5f, x, y, w, h, r)) * 32);
    px(x + i, y + j, c, a); px(x + w - 1 - i, y + j, c, a);
    px(x + i, y + h - 1 - j, c, a); px(x + w - 1 - i, y + h - 1 - j, c, a);
  }
}
void Canvas::frame(int x, int y, int w, int h, float r, float t, Color c) {
  const int T = (int)ceilf(fmax2(r, t));
  for (int j = imax(y, cy0_); j < imin(y + h, cy1_); j++) {
    const bool side = j >= y + T && j < y + h - T;
    for (int i = x; i < x + w; i++) {
      if (side && i == x + T) i = x + w - T;
      const float d = roundDist(i + 0.5f, j + 0.5f, x, y, w, h, r);
      px(i, j, c, (int)(fmin2(0.5f - d, 0.5f + d + t) * 32));
    }
  }
}
void Canvas::line(float x0, float y0, float x1, float y1, float w, Color c) {
  const float r = w / 2, pad = r + 1;
  const int ya = imax(cy0_, ifloor(fmin2(y0, y1) - pad)), yb = imin(cy1_, ifloor(fmax2(y0, y1) + pad) + 1);
  if (ya >= yb || fmax2(x0, x1) + pad < cx0_ || fmin2(x0, x1) - pad > cx1_) return;
  const float dx = x1 - x0, dy = y1 - y0, L2 = dx * dx + dy * dy, inv = L2 > 0 ? 1 / L2 : 0;
  const float lx = fmin2(x0, x1) - pad, rx = fmax2(x0, x1) + pad;
  const float half = fabsf(dy) > 1e-3f ? pad * sqrtf(L2) / fabsf(dy) : 1e6f;
  for (int y = ya; y < yb; y++) {
    const float py = y + 0.5f;
    float a = lx, b = rx;
    if (half < 1e5f) { const float mx = x0 + (py - y0) * dx / dy; a = fmax2(a, mx - half); b = fmin2(b, mx + half); }
    const int xa = imax(cx0_, ifloor(a)), xb = imin(cx1_, ifloor(b) + 1);
    for (int x = xa; x < xb; x++) {
      const float qx = x + 0.5f - x0, qy = py - y0;
      const float t = fmax2(0, fmin2(1, (qx * dx + qy * dy) * inv));
      const float ex = qx - t * dx, ey = qy - t * dy, d2 = ex * ex + ey * ey;
      if (d2 < (r + 0.5f) * (r + 0.5f)) px(x, y, c, (int)((r + 0.5f - sqrtf(d2)) * 32));
    }
  }
}
void Canvas::dash(float x0, float y0, float x1, float y1, float w, float on, float off, Color c) {
  const float dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy);
  if (L < 1 || L > 4000) return;
  for (float s = 0; s < L; s += on + off) {
    const float e = fmin2(L, s + on);
    line(x0 + dx * s / L, y0 + dy * s / L, x0 + dx * e / L, y0 + dy * e / L, w, c);
  }
}
void Canvas::ring(float x, float y, float r0, float r1, Color c) {
  const int ya = imax(cy0_, ifloor(y - r1 - 1)), yb = imin(cy1_, ifloor(y + r1 + 2));
  for (int j = ya; j < yb; j++) {
    const float dy = j + 0.5f - y, o2 = (r1 + 0.5f) * (r1 + 0.5f) - dy * dy;
    if (o2 <= 0) continue;
    const float ox = sqrtf(o2), i2 = (r0 - 0.5f) * (r0 - 0.5f) - dy * dy;
    const float ix = r0 > 0.5f && i2 > 0 ? sqrtf(i2) : -1;
    for (int i = imax(cx0_, ifloor(x - ox)); i < imin(cx1_, ifloor(x + ox) + 1); i++) {
      const float dx = i + 0.5f - x;
      if (ix > 0 && fabsf(dx) < ix - 1) { i = ifloor(x + ix - 1); continue; }
      const float d = sqrtf(dx * dx + dy * dy);
      float a = fmin2(1, r1 + 0.5f - d);
      if (r0 > 0) a = fmin2(a, d - r0 + 0.5f);
      px(i, j, c, (int)(a * 32));
    }
  }
}
void Canvas::arc(float x, float y, float r0, float r1, float a0, float a1, Color c) {
  if (a1 - a0 < 0.5f) return;
  if (!sees(ifloor(y - r1 - 1), (int)(2 * r1 + 3))) return;
  const int n = imax(2, imin(30, (int)((a1 - a0) / 6) + 1));
  float p[124];
  for (int i = 0; i <= n; i++) {
    const float a = (a0 + (a1 - a0) * i / n) * 0.01745329f, s = sinf(a), k = cosf(a);
    p[2 * i] = x + r1 * s; p[2 * i + 1] = y - r1 * k;
    p[2 * (2 * n + 1 - i)] = x + r0 * s; p[2 * (2 * n + 1 - i) + 1] = y - r0 * k;
  }
  poly(p, 2 * n + 2, c);
}
void Canvas::poly(const float* p, int n, Color c) {
  float lo = 1e9f, hi = -1e9f, xl = 1e9f, xr = -1e9f;
  for (int i = 0; i < n; i++) {
    lo = fmin2(lo, p[2 * i + 1]); hi = fmax2(hi, p[2 * i + 1]);
    xl = fmin2(xl, p[2 * i]); xr = fmax2(xr, p[2 * i]);
  }
  if (xr < cx0_ || xl > cx1_) return;
  float cov[SCR_W + 1];
  for (int y = imax(cy0_, ifloor(lo)); y < imin(cy1_, ifloor(hi) + 1); y++) {
    memset(cov, 0, sizeof cov);
    for (int s = 0; s < 4; s++) {
      const float sy = y + 0.125f + s * 0.25f;
      float xs[24]; int m = 0;
      for (int i = 0, j = n - 1; i < n; j = i++) {
        const float yi = p[2 * i + 1], yj = p[2 * j + 1];
        if ((yi > sy) == (yj > sy) || m >= 24) continue;
        float v = p[2 * i] + (sy - yi) * (p[2 * j] - p[2 * i]) / (yj - yi);
        int k = m++;
        while (k > 0 && xs[k - 1] > v) { xs[k] = xs[k - 1]; k--; }
        xs[k] = v;
      }
      for (int k = 0; k + 1 < m; k += 2) {
        const float a = fmax2(xs[k], cx0_), b = fmin2(xs[k + 1], cx1_);
        if (b <= a) continue;
        const int ia = ifloor(a), ib = ifloor(b);
        if (ia == ib) cov[ia] += (b - a) * 0.25f;
        else {
          cov[ia] += (ia + 1 - a) * 0.25f;
          for (int q = ia + 1; q < ib; q++) cov[q] += 0.25f;
          if (ib < SCR_W) cov[ib] += (b - ib) * 0.25f;
        }
      }
    }
    for (int x = imax(cx0_, ifloor(xl)); x < imin(cx1_, ifloor(xr) + 1); x++)
      if (cov[x] > 0) px(x, y, c, (int)(cov[x] * 32 + 0.5f));
  }
}
void Canvas::shape(float x, float y, float deg, const int8_t* q, int n, float k, Color fill, Color edge, float ew) {
  float p[48];
  const float s = sinf(deg * 0.01745329f), t = cosf(deg * 0.01745329f);
  for (int i = 0; i < n && i < 24; i++) {
    p[2 * i] = x + (q[2 * i] * t - q[2 * i + 1] * s) * k;
    p[2 * i + 1] = y + (q[2 * i] * s + q[2 * i + 1] * t) * k;
  }
  if (ew > 0) for (int i = 0, j = n - 1; i < n; j = i++) line(p[2 * j], p[2 * j + 1], p[2 * i], p[2 * i + 1], ew * 2, edge);
  poly(p, n, fill);
}

// ---------------------------------------------------------------- parity fill
void Canvas::parityBegin() { memset(sBits, 0, sizeof sBits); }
void Canvas::parityEdge(float x0, float y0, float x1, float y1) {
  if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; }
  // rows whose centre lies in [y0, y1)
  int a = y0 <= cy0_ ? cy0_ : (int)ceilf(y0 - 0.5f), b = y1 >= cy1_ ? cy1_ : (int)ceilf(y1 - 0.5f);
  if (a < cy0_) a = cy0_;
  if (a >= b) return;
  const float k = (x1 - x0) / (y1 - y0);
  float x = x0 + (a + 0.5f - y0) * k;
  for (int y = a; y < b; y++, x += k) {
    if (x >= cx1_) continue;
    const int i = x <= cx0_ ? cx0_ : (int)(x + 0.5f);
    sBits[y - y0_][i >> 5] ^= 1u << (i & 31);
  }
}
void Canvas::parityHatch(Color c, int step, bool back) {
  for (int y = cy0_; y < cy1_; y++) {
    const uint32_t* b = sBits[y - y0_];
    Color* p = buf_ + (y - y0_) * SCR_W;
    uint32_t in = 0;
    for (int x = 0; x < cx1_; x++) {
      in ^= b[x >> 5] >> (x & 31) & 1;
      if (in && x >= cx0_ && (back ? x + SCR_H - y : x + y) % step == 0) p[x] = c;
    }
  }
}
void Canvas::parityFill(Color c) {
  for (int y = cy0_; y < cy1_; y++) {
    const uint32_t* b = sBits[y - y0_];
    Color* p = buf_ + (y - y0_) * SCR_W;
    uint32_t in = 0;
    for (int w = 0; w < SCR_W; w += 32) {
      uint32_t v = b[w >> 5];
      if (!v && !in) continue;
      for (int i = 0; i < 32; i++) {
        in ^= (v >> i) & 1;
        const int x = w + i;
        if (in && x >= cx0_ && x < cx1_) p[x] = c;
      }
    }
  }
}

// ---------------------------------------------------------------- text
static int slotOf(const char*& s) {
  const uint8_t c = (uint8_t)*s++;
  if (c < 0x80) return c >= 32 && c < 127 ? c - 32 : 0;
  if (c == 0xC2) { const uint8_t d = (uint8_t)*s++; return d == 0xB0 ? 95 : d == 0xB7 ? 97 : 0; }
  const uint8_t d = *s ? (uint8_t)*s++ : 0, e = *s ? (uint8_t)*s++ : 0;
  if (c == 0xE2 && d == 0x80 && e == 0x93) return 96;
  if (c == 0xE2 && d == 0x88 && e == 0x92) return 98;
  if (c == 0xE0 && d == 0xA4 && e == 0x85) return 99;
  return 0;
}
void Canvas::glyph(float x, int base, const Font& f, int slot, Color c) {
  if (slot >= f.count) return;
  const Glyph& g = f.glyphs[slot];
  const int gx = ifloor(x + 0.5f) + g.x, gy = base - g.top, stride = (g.w + 1) / 2;
  if (gx >= cx1_ || gx + g.w <= cx0_) return;
  for (int j = imax(0, cy0_ - gy); j < g.h && gy + j < cy1_; j++) {
    const uint8_t* b = f.bits + g.off + j * stride;
    for (int i = 0; i < g.w; i++) {
      const int v = i & 1 ? b[i >> 1] & 15 : b[i >> 1] >> 4;
      if (v) px(gx + i, gy + j, c, v == 15 ? 32 : v * 2 + 1);
    }
  }
}
int Canvas::run(float x, int base, FontId fid, Color c, const Line& l, int from, int to, bool draw) {
  const Font& f = kFonts[fid];
  const float x0 = x;
  int idx = 0;
  for (int i = 0; i < l.n_; i++) {
    const int tx = l.seg_[i].tx;
    if (tx >= 0 && sMarathi) {
      const float k = f.size / 1000.0f;
      for (int j = kMrOff[tx]; j < kMrOff[tx + 1]; j += 4, idx++) {
        if (idx < from || idx >= to) continue;
        const int16_t* r = kMrRun + j;
        if (draw) glyph(x + r[1] * k, base - ifloor(r[2] * k + 0.5f), f, r[0], c);
        x += r[3] * k;
      }
    } else {
      for (const char* s = tx >= 0 ? kEn[tx] : l.buf_ + l.seg_[i].at; *s; idx++) {
        const int sl = slotOf(s);
        if (idx < from || idx >= to) continue;
        if (draw) glyph(x, base, f, sl, c);
        x += f.glyphs[sl].adv16 / 16.0f;
      }
    }
  }
  return (int)ceilf(x - x0);
}
static FontId smaller(FontId f) { return f == F13 ? F13 : (FontId)(f - 1); }
#ifdef MATSYA_SIM
void (*gTextTap)(const char*, int, int) = nullptr;
#endif
int Canvas::text(int x, int y, FontId f, Color c, const Line& l, Align a, int maxW) {
#ifdef MATSYA_SIM
  if (gTextTap && sees(y, 1)) {
    char s[160] = "";
    for (int i = 0; i < l.n_; i++) strncat(s, l.seg_[i].tx >= 0 ? kEn[l.seg_[i].tx] : l.buf_ + l.seg_[i].at, sizeof s - strlen(s) - 1);
    gTextTap(s, x, y);
  }
#endif
  if (sMarathi && f > F24) for (int i = 0; i < l.n_; i++) if (l.seg_[i].tx >= 0) f = F24;
  int w = l.width(f);
  while (maxW > 0 && w > maxW && f != F13) { f = smaller(f); w = l.width(f); }
  if (maxW > 0 && w > maxW) {
    gTextOverflows++;
    snprintf(gTextOverflowLast, sizeof gTextOverflowLast, "%d>%d '%s'", w, maxW, l.n_ && l.seg_[0].tx >= 0 ? kEn[l.seg_[0].tx] : l.buf_);
  }
  const int base = y + (kFonts[f].cap + 1) / 2;
  const float sx = a == AL_LEFT ? x : a == AL_RIGHT ? x - w : x - w / 2.0f;
  if (sees(base - 2 * kFonts[f].size, 3 * kFonts[f].size)) run(sx, base, f, c, l, 0, 1 << 20, true);
  return w;
}
void Canvas::wrap(int x, int y, int w, FontId f, Color c, Tx t, Align a, int lineH, int maxLines) {
  const Line l(t);
#ifdef MATSYA_SIM
  if (gTextTap && sees(y, 1)) gTextTap(kEn[t], x, y);
#endif
  if (sMarathi && f > F24) f = F24;
  int brk[40], nb = 0, n = 0;  // glyph index of each space, then the end
  if (sMarathi) {
    const Font& ft = kFonts[f];
    for (int j = kMrOff[t]; j < kMrOff[t + 1]; j += 4, n++)
      if (nb < 39 && ft.glyphs[kMrRun[j]].w == 0 && kMrRun[j + 3] > 100) brk[nb++] = n;
  } else {
    for (const char* s = kEn[t]; *s; n++) if (slotOf(s) == 0 && nb < 39) brk[nb++] = n;
  }
  brk[nb++] = n;
  int st[8], en[8], cnt = 0;
  for (;; f = smaller(f)) {
    bool ok = true;
    int from = 0;
    for (cnt = 0; from < n && cnt < 8; cnt++) {
      int end = -1;
      for (int i = 0; i < nb; i++)
        if (brk[i] > from && (end < 0 || run(0, 0, f, c, l, from, brk[i], false) <= w)) end = brk[i];
      if (run(0, 0, f, c, l, from, end, false) > w) ok = false;
      st[cnt] = from; en[cnt] = end; from = end + 1;
    }
    if (ok && cnt <= maxLines) break;
    if (f == F13) {
      gTextOverflows++;
      snprintf(gTextOverflowLast, sizeof gTextOverflowLast, "wrap '%s'", kEn[t]);
      break;
    }
  }
  for (int i = 0; i < cnt && i < maxLines; i++) {
    const int lw = run(0, 0, f, c, l, st[i], en[i], false);
    const float sx = a == AL_LEFT ? x : a == AL_RIGHT ? x + w - lw : x + (w - lw) / 2.0f;
    run(sx, y + i * lineH + (kFonts[f].cap + 1) / 2, f, c, l, st[i], en[i], true);
  }
}

}  // namespace mui
