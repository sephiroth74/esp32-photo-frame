// From photo to panel frame: crop, resize, colors, dithering, rotation. All row by row.
#pragma once
#include "photoframe/dither.h"
#include "photoframe/frame.h"
#include "photoframe/resample.h"

namespace pf {

// To be raised when the same photo and options start giving a different result, like the fingerprints in tests/golden.h:
// the frame then converts its photos again.
constexpr int kConversionVersion = 1;

struct RenderOptions {
  uint8_t rotation = 0;             // how the frame is viewed, quarter turns
  uint8_t exif = 1;                 // EXIF orientation of the photo, 1..8
  Rect room;                        // part of the screen left to photos, as seen by the viewer; empty = the whole screen
  Rect dest;                        // area to fill, as seen by the viewer; empty = see photo_area()
  bool whole_if_turned = false;     // without dest, a photo turned the other way from the screen is not cropped
  RectF focus;                      // area not to cut off (faces), on the upright photo; empty = center
  const Palette *palette = nullptr; // nullptr = ideal palette of the panel
  Dither dither = Dither::FloydSteinberg;
  float strength = 1.0f;
  // 1 = unchanged. Brightness and contrast bend the tones: black stays black and white stays white.
  float brightness = 1.0f, contrast = 1.0f, saturation = 1.0f;
};

// Where to start from for a photo on this panel. The web interface and the apps can then change it for each photo.
RenderOptions suggested_options(const Panel &panel);

// Size of a photo once turned upright according to EXIF.
Size upright_size(Size stored, uint8_t exif);

// Crop with the proportions of target, centered or moved so that it contains focus. Coordinates of the upright photo.
Rect cover_crop(Size upright, Size target, const RectF &focus);

// The same crop in the coordinates of the photo as it is stored, turned according to options.exif.
Rect source_crop(Size stored, Size target, const RenderOptions &options);

// Largest area, centered on the screen, where the whole photo fits.
Rect contain_rect(Size viewer, Size upright);

// options.room, or the whole screen.
Rect photo_room(const Panel &panel, const RenderOptions &options);
// Where the photo goes, as seen by the viewer: options.dest, the whole room, or a part of it with white borders around.
Rect photo_area(const Panel &panel, Size stored, const RenderOptions &options);

class Renderer {
public:
  // frame must already be created for the panel: areas outside options.dest are left untouched.
  Status begin(const Panel &panel, Size stored, const RenderOptions &options, Frame &frame);
  // RGB rows of the photo as it is stored, from top to bottom.
  void push(const uint8_t *rgb) { resampler_.push(rgb); }
  bool complete() const { return rows_ == scan_.h; }

private:
  static void on_row(void *self, int y, const uint8_t *rgb);
  static void on_inks(void *self, int y, const uint8_t *inks);
  Point place(int x, int y) const; // from the photo scan to the native frame
  bool adjusts() const { return options_.brightness != 1.0f || options_.contrast != 1.0f || options_.saturation != 1.0f; }

  RenderOptions options_;
  Frame *frame_ = nullptr;
  Size native_, scan_;
  Resampler resampler_;
  Ditherer ditherer_;
  Buffer<uint8_t> adjusted_;
  uint8_t tones_[256]; // brightness and contrast together
  int rows_ = 0;
};

// Paired photos: two photos turned the other way from the frame fill half of the screen each.
bool wants_pair(Size viewer, Size upright);
// Half number index (0 or 1) of the room, or of the whole screen, with gap pixels in between.
Rect pair_slot(const Rect &room, int index, int gap);
inline Rect pair_slot(Size viewer, int index, int gap) { return pair_slot(Rect{0, 0, viewer.w, viewer.h}, index, gap); }
int pair_gap(const Panel &panel); // 2 mm

// The bar with the day does not cover the photo, which gets the rest of the screen.
int day_bar_height(const Panel &panel); // 16 mm
Rect room_beside_day_bar(const Panel &panel, uint8_t rotation, bool bar_at_bottom);

} // namespace pf
