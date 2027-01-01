// The C interface must give the same file as the engine used directly.
#include "photoframe.h"
#include "photoframe/pfr.h"
#include "test_util.h"

using namespace pf;

int main() {
  const Picture picture = test_picture(400, 300);
  for (size_t p = 0; const Panel *panel = panel_at(p); p++)
    for (int channels : {3, 4}) {
      Frame frame;
      Renderer renderer;
      RenderOptions direct = suggested_options(*panel);
      direct.rotation = 1;
      direct.contrast = 1.2f;
      direct.dest = {10, 20, 300, 200};
      CHECK(frame.create(*panel) == Status::Ok && renderer.begin(*panel, {400, 300}, direct, frame) == Status::Ok);
      for (int y = 0; y < 300; y++)
        renderer.push(picture.row(y));

      std::vector<uint8_t> pixels;
      for (size_t i = 0; i < picture.rgb.size(); i += 3) {
        pixels.insert(pixels.end(), {picture.rgb[i], picture.rgb[i + 1], picture.rgb[i + 2]});
        if (channels == 4)
          pixels.push_back(255);
      }
      pf_image *image = pf_image_create(panel->id, 1);
      CHECK(image != nullptr);
      pf_options options;
      pf_default_options(&options, panel->id);
      options.contrast = 1.2f;
      options.dest_x = 10, options.dest_y = 20, options.dest_w = 300, options.dest_h = 200;
      CHECK(pf_image_begin(image, 400, 300, &options) == 0);
      CHECK(pf_image_rows(image, pixels.data(), 100, channels) == 0 && !pf_image_complete(image));
      CHECK(pf_image_rows(image, pixels.data() + size_t(100) * 400 * channels, 200, channels) == 0 && pf_image_complete(image));

      size_t size = 0;
      const uint8_t *preview = pf_image_preview(image, &size);
      CHECK(preview && size == size_t(pf_image_width(image)) * pf_image_height(image) * 4);
      const uint8_t *file = pf_image_encode(image, &size);
      Buffer<uint8_t> expected;
      CHECK(pfr_encode(frame, pfr_header_for(frame, 1), expected));
      CHECK(file && size > expected.size() && std::memcmp(file + 32, expected.data() + 32, expected.size() - 32) == 0); // then the thumbnail

      // The same file, opened by an image that was turned in another way.
      preview = pf_image_preview(image, &size);
      const std::vector<uint8_t> seen(preview, preview + size);
      pf_image *opened = pf_image_create(panel->id, 0);
      CHECK(pf_image_open(opened, expected.data(), expected.size()) == 0);
      CHECK(pf_image_width(opened) == pf_image_width(image) && pf_image_height(opened) == pf_image_height(image));
      preview = pf_image_preview(opened, &size);
      CHECK(preview && size == seen.size() && std::memcmp(preview, seen.data(), size) == 0);
      expected[expected.size() / 2] ^= 1;
      CHECK(pf_image_open(opened, expected.data(), expected.size()) != 0 && pf_image_open(opened, expected.data(), 100) != 0);
      pf_image_free(opened);
      options.dither = 9;
      CHECK(pf_image_begin(image, 400, 300, &options) != 0);
      pf_image_free(image);
    }
  CHECK(pf_image_create("missing", 0) == nullptr);
  const size_t before = memory_in_use();
  pf_free(pf_alloc(1000));
  CHECK(memory_in_use() == before);

  // What was written on the photo, and the photo it was.
  {
    pf_image *image = pf_image_create("GDEP073E01", 0);
    CHECK(pf_image_describe(image, "sea.jpg", 2025, 8, 14) == 0 && pf_image_describe(image, "sky.jpg", 0, 0, 0) == 0);
    CHECK(pf_image_describe(image, "sun.jpg", 0, 0, 0) != 0);
    pf_image_set_drawn(image, PF_DATE_DRAWN);
    size_t size = 0;
    const uint8_t *file = pf_image_encode(image, &size);
    MemoryReader reader(file, size);
    PfrHeader header;
    PfrDetails details;
    CHECK(pfr_read_info(reader, header, details) == Status::Ok && header.drawn == kDateDrawn && details.count == 2);
    Buffer<uint8_t> small;
    CHECK(pfr_read_thumbnail(reader, header, small) && small.size() > 500);
    CHECK(!std::strcmp(details.photos[0].file, "sea.jpg") && (details.photos[0].taken == Date{2025, 8, 14, 0}));
    pf_image_free(image);
  }

  // Transparent = white.
  pf_image *image = pf_image_create("GDEP073E01", 0);
  pf_options options;
  pf_default_options(&options, "GDEP073E01");
  const std::vector<uint8_t> clear(16 * 16 * 4, 0);
  CHECK(pf_image_begin(image, 16, 16, &options) == 0 && pf_image_rows(image, clear.data(), 16, 4) == 0);
  size_t size = 0;
  const uint8_t *preview = pf_image_preview(image, &size);
  bool white = true;
  for (size_t i = 0; i < size; i++)
    white &= preview[i] == 255;
  CHECK(white);
  pf_image_free(image);
  return test_result();
}
