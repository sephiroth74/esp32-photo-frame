#include "golden.h"
#include "test_util.h"

using pf::Dither;

// Dopo una modifica voluta al motore: test_golden --print stampa le righe nuove.
const GoldenCase kGolden[] = {
    {"GDEP073E01", 0, Dither::FloydSteinberg, false, false, 0x4416C688},
    {"GDEP073E01", 1, Dither::Atkinson, true, false, 0xEC0E2BEE},
    {"GDEP073E01", 2, Dither::Stucki, false, false, 0x7E22F470},
    {"GDEP073E01", 3, Dither::Jarvis, true, false, 0x32BD5ED1},
    {"GDEP073E01", 0, Dither::Ordered, false, false, 0x723149AD},
    {"GDEB0709E01", 1, Dither::FloydSteinberg, true, false, 0xB198C567},
    {"GDEB0709E01", 2, Dither::Atkinson, false, true, 0xC0748989},
    {"GDEB0709E01", 3, Dither::Stucki, true, false, 0xF3685EC2},
    {"GDEB0709E01", 0, Dither::Jarvis, false, false, 0x5EE67204},
    {"GDEB0709E01", 1, Dither::Ordered, true, true, 0xA55FCE70},
    {"GDEY075T7", 2, Dither::FloydSteinberg, false, false, 0xFC5CAEE8},
    {"GDEY075T7", 3, Dither::Atkinson, true, false, 0x5E15BCD6},
    {"GDEY075T7", 0, Dither::Stucki, false, false, 0x0C7644FF},
    {"GDEY075T7", 1, Dither::Jarvis, true, false, 0xE73E9A83},
    {"GDEY075T7", 2, Dither::Ordered, false, false, 0x23C2D1BB},
};
const int kGoldenCount = int(sizeof(kGolden) / sizeof(kGolden[0]));

int main(int argc, char **) {
  if (argc > 1) {
    const char *const names[] = {"FloydSteinberg", "Atkinson", "Stucki", "Jarvis", "Ordered"};
    int i = 0;
    for (size_t p = 0; const pf::Panel *panel = pf::panel_at(p); p++)
      for (int d = 0; d < 5; d++, i++) {
        GoldenCase c = {panel->id, uint8_t(i % 4), Dither(d), i % 2 == 1, panel->measured && i % 3 == 0, 0};
        std::printf("    {\"%s\", %d, Dither::%s, %s, %s, 0x%08X},\n", c.panel, c.rotation, names[d], c.adjusted ? "true" : "false",
                    c.measured ? "true" : "false", unsigned(golden_crc(c)));
      }
    return 0;
  }
  CHECK(kGoldenCount > 0);
  for (const GoldenCase &c : kGolden) {
    const uint32_t crc = golden_crc(c);
    CHECK_MSG(crc == c.crc, "%s, metodo %d: 0x%08X", c.panel, int(c.dither), unsigned(crc));
  }
  return test_result();
}
