// Supported panels and inks. Adding a panel only takes one row in panel.cpp.
#pragma once
#include "photoframe/base.h"

namespace pf {

// 4-bit codes that Spectra 6 panels receive as they are.
enum Ink : uint8_t { kBlack = 0, kWhite = 1, kYellow = 2, kRed = 3, kBlue = 5, kGreen = 6 };

enum class ColorMode : uint8_t { BlackWhite = 0, SixColor = 1 };
enum class PixelFormat : uint8_t { Mono1 = 0, Color4 = 1 };

inline PixelFormat pixel_format(ColorMode mode) { return mode == ColorMode::SixColor ? PixelFormat::Color4 : PixelFormat::Mono1; }

struct InkColor {
  Ink ink;
  uint8_t r, g, b; // sRGB
};

struct Palette {
  const InkColor *colors;
  uint8_t count;
  // Color of an ink; black if missing.
  const InkColor &find(uint8_t ink) const;
};

extern const Palette kIdealSixColor;
extern const Palette kIdealBlackWhite;

struct Panel {
  const char *id; // also the value of custom_panel in platformio.ini
  const char *name;
  uint16_t width, height; // native scan order
  uint16_t ppi;
  ColorMode mode;
  const Palette *ideal;    // pure colors
  const Palette *measured; // real colors from the datasheet, nullptr if unknown

  Size native() const { return {width, height}; }
  // Size as seen by the viewer. rotation: quarter turns, like Adafruit_GFX.
  Size viewer(uint8_t rotation) const { return rotation & 1 ? Size{height, width} : native(); }
};

const Panel *find_panel(const char *id);
const Panel *panel_at(size_t index); // nullptr past the last one

// Rotation to use for a portrait or landscape frame.
uint8_t rotation_for(const Panel &panel, bool portrait, bool upside_down = false);

} // namespace pf
