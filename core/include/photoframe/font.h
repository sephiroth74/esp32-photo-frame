// Font a 1 bit, generati da tools/gen_fonts.py per il font e i PPI scelti in compilazione.
#pragma once
#include <cstdint>

namespace pf {

struct Glyph {
  uint16_t codepoint;
  uint8_t width, height;
  int8_t left, top; // dalla penna; top è negativo sopra la linea di base
  uint8_t advance;
  uint32_t offset; // righe allineate al byte
};

struct Font {
  const Glyph *glyphs; // ordinati per codepoint
  const uint8_t *bits;
  uint16_t count;
  uint8_t ascent, line_height;
  // Il glifo di un carattere, "?" se manca.
  const Glyph &glyph(uint32_t codepoint, bool *found = nullptr) const;
};

struct FontSet {
  uint16_t ppi;
  const Font *title, *body, *small, *code;
};

// Font più vicini ai PPI richiesti. Nel firmware ci sono solo quelli del suo pannello.
const FontSet &fonts_for(int ppi);

} // namespace pf
