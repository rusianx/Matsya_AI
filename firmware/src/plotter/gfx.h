#pragma once
// Small software renderer: draws one 240x80 strip of the screen at a time into RGB565.
// No Arduino or TFT_eSPI here, so the PC simulator and the tests run exactly this code.
#include <stdint.h>
#include <stddef.h>
#include "gen_strings.h"

namespace mui {

typedef uint16_t Color;
constexpr Color rgb(uint32_t h) {
  return (Color)(((h >> 8) & 0xF800) | ((h >> 5) & 0x07E0) | ((h >> 3) & 0x001F));
}

constexpr int SCR_W = 240, SCR_H = 320, STRIP_H = 80;

struct Glyph { uint32_t off; uint8_t w, h; int8_t x, top; uint16_t adv16; };
struct Font { uint8_t size, cap; uint16_t count; const Glyph* glyphs; const uint8_t* bits; };
enum FontId : uint8_t { F13, F15, F18, F24, F34, F50, FONT_COUNT };  // F34, F50: no Marathi
extern const Font kFonts[FONT_COUNT];

enum Align : uint8_t { AL_LEFT, AL_CENTER, AL_RIGHT };

void setMarathi(bool on);
bool isMarathi();

// A line of text mixing translated words and formatted values.
class Line {
 public:
  Line() : n_(0), used_(0) {}
  Line(Tx t) : Line() { add(t); }
  Line(const char* s) : Line() { add(s); }
  Line& add(Tx t);
  Line& add(const char* s);  // copied
  Line& add(const Line& l);
  Line& fmt(const char* f, ...);
  int width(FontId f) const;
  bool empty() const { return n_ == 0; }

 private:
  friend class Canvas;
  struct Seg { int16_t tx; uint8_t at; } seg_[8];
  uint8_t n_, used_;
  char buf_[72];
};

class Canvas {
 public:
  Canvas(Color* buf, int y0, int h) : buf_(buf), y0_(y0), h_(h) { noClip(); }
  void clip(int x, int y, int w, int h);
  void noClip() { clip(0, 0, SCR_W, SCR_H); }
  // true when the rows y..y+h-1 touch this strip
  bool sees(int y, int h) const { return y < cy1_ && y + h > cy0_; }

  void rect(int x, int y, int w, int h, Color c);
  void blend(int x, int y, int w, int h, Color c, uint8_t a32);
  void round(int x, int y, int w, int h, float r, Color c);
  void frame(int x, int y, int w, int h, float r, float t, Color c);
  void line(float x0, float y0, float x1, float y1, float w, Color c);
  void dash(float x0, float y0, float x1, float y1, float w, float on, float off, Color c);
  void disc(float x, float y, float r, Color c) { ring(x, y, 0, r, c); }
  void ring(float x, float y, float r0, float r1, Color c);
  // a0..a1 clockwise degrees from north
  void arc(float x, float y, float r0, float r1, float a0, float a1, Color c);
  void poly(const float* xy, int n, Color c);  // small shapes, anti-aliased, even-odd
  // points rotated clockwise by deg around (x, y) and scaled
  void shape(float x, float y, float deg, const int8_t* pts, int n, float k, Color fill, Color edge = 0, float edgeW = 0);

  // y is the middle of the capital letters. Shrinks to the next font if wider than maxW.
  int text(int x, int y, FontId f, Color c, const Line& l, Align a = AL_LEFT, int maxW = 0);
  void wrap(int x, int y, int w, FontId f, Color c, Tx t, Align a, int lineH, int maxLines);

  // Large shapes: toggle edges into a bit plane, then fill everything with odd parity.
  void parityBegin();
  void parityEdge(float x0, float y0, float x1, float y1);
  void parityFill(Color c);
  void parityHatch(Color c, int step, bool back);  // thin diagonal lines instead of a solid colour
  int clipX0() const { return cx0_; }
  int clipX1() const { return cx1_; }
  int clipY0() const { return cy0_; }
  int clipY1() const { return cy1_; }

 private:
  friend class Line;
  void px(int x, int y, Color c, int a32);
  void glyph(float x, int base, const Font& f, int slot, Color c);
  int run(float x, int base, FontId f, Color c, const Line& l, int from, int to, bool draw);
  Color* buf_;
  int y0_, h_, cx0_, cy0_, cx1_, cy1_;
};

// Text that did not fit even in the smallest font, counted so the tests can fail on it.
extern int gTextOverflows;
extern char gTextOverflowLast[64];
#ifdef MATSYA_SIM
extern void (*gTextTap)(const char* english, int x, int y);  // tests read the screen through this
#endif

}  // namespace mui
