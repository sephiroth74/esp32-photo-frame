// Da foto a frame del pannello: ritaglio, ridimensionamento, colori, dithering, rotazione. Tutto a righe.
#pragma once
#include "photoframe/dither.h"
#include "photoframe/frame.h"
#include "photoframe/resample.h"

namespace pf {

struct RenderOptions {
  uint8_t rotation = 0;             // come guarda la cornice, quarti di giro
  uint8_t exif = 1;                 // orientamento EXIF della foto, 1..8
  Rect dest;                        // zona da riempire, vista da chi guarda; vuota = tutto lo schermo
  RectF focus;                      // zona da non tagliare (i volti), sulla foto raddrizzata; vuota = centro
  const Palette *palette = nullptr; // nullptr = palette ideale del pannello
  Dither dither = Dither::FloydSteinberg;
  float strength = 1.0f;
  float brightness = 1.0f, contrast = 1.0f, saturation = 1.0f; // 1 = invariato
};

// Dimensioni di una foto dopo averla raddrizzata secondo l'EXIF.
Size upright_size(Size stored, uint8_t exif);

// Ritaglio con le proporzioni di target, centrato oppure spostato perché contenga focus. Coordinate della foto raddrizzata.
Rect cover_crop(Size upright, Size target, const RectF &focus);

// Zona più grande, centrata sullo schermo, in cui la foto entra intera.
Rect contain_rect(Size viewer, Size upright);

class Renderer {
public:
  // frame dev'essere già creato per il pannello: le zone fuori da options.dest non vengono toccate.
  Status begin(const Panel &panel, Size stored, const RenderOptions &options, Frame &frame);
  // Righe RGB della foto così com'è salvata, dall'alto al basso.
  void push(const uint8_t *rgb) { resampler_.push(rgb); }
  bool complete() const { return rows_ == scan_.h; }

private:
  static void on_row(void *self, int y, const uint8_t *rgb);
  static void on_inks(void *self, int y, const uint8_t *inks);
  Point place(int x, int y) const; // dalla scansione della foto al frame nativo
  bool adjusts() const { return options_.brightness != 1.0f || options_.contrast != 1.0f || options_.saturation != 1.0f; }

  RenderOptions options_;
  Frame *frame_ = nullptr;
  Size native_, scan_;
  Resampler resampler_;
  Ditherer ditherer_;
  Buffer<uint8_t> adjusted_;
  int rows_ = 0;
};

// Foto accoppiate: due foto girate nel verso opposto alla cornice riempiono metà schermo ciascuna.
bool wants_pair(Size viewer, Size upright);
// Metà numero index (0 o 1) dello schermo, con gap pixel in mezzo.
Rect pair_slot(Size viewer, int index, int gap);

} // namespace pf
