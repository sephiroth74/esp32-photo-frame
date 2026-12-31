#include "commands.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

bool write_png(const std::filesystem::path &file, const pf::Frame &frame, const pf::Panel &panel, uint8_t rotation) {
  const pf::Size view = panel.viewer(rotation);
  std::vector<uint8_t> rgb;
  rgb.reserve(size_t(view.w) * view.h * 3);
  for (int y = 0; y < view.h; y++)
    for (int x = 0; x < view.w; x++) {
      const pf::Point p = pf::to_native({x, y}, panel.native(), rotation);
      const pf::InkColor &c = panel.ideal->find(frame.get(p.x, p.y));
      rgb.insert(rgb.end(), {c.r, c.g, c.b});
    }
  return stbi_write_png(file.string().c_str(), view.w, view.h, 3, rgb.data(), view.w * 3) != 0;
}
