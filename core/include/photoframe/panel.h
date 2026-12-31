// Pannelli supportati e inchiostri. Per aggiungere un pannello basta una riga in panel.cpp.
#pragma once
#include "photoframe/base.h"

namespace pf {

// Codici a 4 bit che i pannelli Spectra 6 ricevono così come sono.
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
  // Colore di un inchiostro; nero se non c'è.
  const InkColor &find(uint8_t ink) const;
};

extern const Palette kIdealSixColor;
extern const Palette kIdealBlackWhite;

struct Panel {
  const char *id; // stesso nome del flag PANEL_... nel file .ini
  const char *name;
  uint16_t width, height; // ordine nativo di scansione
  uint16_t ppi;
  ColorMode mode;
  const Palette *ideal;    // colori puri
  const Palette *measured; // colori reali dal datasheet, nullptr se sconosciuti

  Size native() const { return {width, height}; }
  // Dimensioni viste da chi guarda. rotation: quarti di giro, come Adafruit_GFX.
  Size viewer(uint8_t rotation) const { return rotation & 1 ? Size{height, width} : native(); }
};

const Panel *find_panel(const char *id);
const Panel *panel_at(size_t index); // nullptr oltre l'ultimo

// Rotazione da usare per avere la cornice in verticale o in orizzontale.
uint8_t rotation_for(const Panel &panel, bool portrait, bool upside_down = false);

} // namespace pf
