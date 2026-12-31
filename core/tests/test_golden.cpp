#include "golden.h"
#include "test_util.h"

using pf::Dither;

int main(int argc, char **) {
  if (argc > 1) {
    const char *const names[] = {"FloydSteinberg", "Atkinson", "Stucki", "Jarvis", "Ordered"};
    int i = 0;
    for (size_t p = 0; const pf::Panel *panel = pf::panel_at(p); p++)
      for (int d = 0; d < 5; d++, i++) {
        const pf::Size photo = i % 3 == 2 ? pf::Size{640, 420} : pf::Size{2101, 1733};
        GoldenCase c = {panel->id, uint8_t(i % 4), Dither(d), i % 2 == 1, panel->measured && i % 3 == 0, photo, 0};
        std::printf("    {\"%s\", %d, pf::Dither::%s, %s, %s, {%d, %d}, 0x%08X},\n", c.panel, c.rotation, names[d],
                    c.adjusted ? "true" : "false", c.measured ? "true" : "false", photo.w, photo.h, unsigned(golden_crc(c)));
      }
    return 0;
  }
  CHECK(kGoldenCount > 0);
  for (const GoldenCase &c : kGolden) {
    const uint32_t crc = golden_crc(c);
    CHECK_MSG(crc == c.crc, "%s, method %d, photo of %dx%d: 0x%08X", c.panel, int(c.dither), c.photo.w, c.photo.h, unsigned(crc));
  }
  return test_result();
}
