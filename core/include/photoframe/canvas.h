// Drawing on a Frame in viewer coordinates, whatever the rotation.
#pragma once
#include "photoframe/font.h"
#include "photoframe/frame.h"

namespace pf {

enum class Align : uint8_t { Left, Center, Right };

enum class Icon : uint8_t { Warning, Battery, Card, Photo, Wifi, Cloud, Bolt, Sun, SunCloud, Clouds, Fog, Rain, Snow, Storm };

class Canvas {
public:
  Canvas(Frame &frame, uint8_t rotation)
      : frame_(frame), native_{frame.width(), frame.height()}, rotation_(rotation & 3),
        size_(rotation & 1 ? Size{frame.height(), frame.width()} : native_) {}

  int width() const { return size_.w; }
  int height() const { return size_.h; }
  // Becomes true if something was drawn outside the screen.
  bool clipped() const { return clipped_; }
  bool has_color() const { return frame_.format() == PixelFormat::Color4; }

  void pixel(int x, int y, uint8_t ink) {
    if (x < 0 || y < 0 || x >= size_.w || y >= size_.h) {
      clipped_ = true;
      return;
    }
    const Point p = to_native({x, y}, native_, rotation_);
    frame_.set(p.x, p.y, ink);
  }
  void fill(Rect r, uint8_t ink);
  void round_rect(Rect r, int radius, uint8_t ink);
  // level: bars from 0 to 3 for Wifi, charge percentage for Battery; -1 = fixed look.
  void icon(Icon icon, int x, int y, int size, int level = -1);

  // One line of UTF-8 text. y is the baseline. Returns the width.
  int text(int x, int y, const char *utf8, const Font &font, uint8_t ink, int length = -1);

  // Text wrapped by words into lines of similar length, inside a column. Returns the height used.
  int paragraph(int x, int y, int width, const char *utf8, const Font &font, uint8_t ink, Align align);

  // QR code inside a square with side at most size. Returns the actual side, 0 if the text does not fit.
  int qr(int x, int y, int size, const char *text);
  static int qr_side(int size, const char *text);

private:
  Frame &frame_;
  Size native_;
  uint8_t rotation_;
  Size size_;
  bool clipped_ = false;
};

// Decodes one UTF-8 character and advances the pointer.
uint32_t next_codepoint(const char *&utf8);
int text_width(const char *utf8, const Font &font, int length = -1);
// fits becomes false if a word is wider than the column.
int paragraph_height(int width, const char *utf8, const Font &font, bool *fits = nullptr);

} // namespace pf
