#include "photoframe/panel.h"
#include <cstring>

namespace pf {

// The order matters: at equal distance the first one wins, as in the original Rust engine.
static const InkColor kIdealSixColors[] = {
    {kBlack, 0, 0, 0},      {kWhite, 255, 255, 255}, {kRed, 255, 0, 0},
    {kYellow, 255, 255, 0}, {kGreen, 0, 255, 0},     {kBlue, 0, 0, 255},
};
static const InkColor kIdealMono[] = {{kBlack, 0, 0, 0}, {kWhite, 255, 255, 255}};

// Datasheet GDEB0709E01 rev. 1.0, par. 11.2: typical Lab values at 25 °C, converted from D50 to sRGB.
static const InkColor kGdeb0709e01Measured[] = {
    {kBlack, 35, 23, 42},    {kWhite, 151, 163, 164}, {kRed, 120, 25, 21},
    {kYellow, 161, 163, 0}, {kGreen, 40, 89, 66},    {kBlue, 44, 74, 139},
};

const Palette kIdealSixColor = {kIdealSixColors, 6};
const Palette kIdealBlackWhite = {kIdealMono, 2};
static const Palette kGdeb0709e01Palette = {kGdeb0709e01Measured, 6};

// The GDEP073E01 has the same kind of inks, but no published measurements: it borrows those of the GDEB0709E01.
static const Panel kPanels[] = {
    {"GDEP073E01", "7.3\" 6 colors", 800, 480, 128, ColorMode::SixColor, &kIdealSixColor, &kGdeb0709e01Palette},
    {"GDEB0709E01", "7.09\" 6 colors", 1200, 1600, 282, ColorMode::SixColor, &kIdealSixColor, &kGdeb0709e01Palette},
    {"GDEY075T7", "7.5\" black and white", 800, 480, 124, ColorMode::BlackWhite, &kIdealBlackWhite, nullptr},
};

const InkColor &Palette::find(uint8_t ink) const {
  for (uint8_t i = 0; i < count; i++)
    if (colors[i].ink == ink)
      return colors[i];
  return colors[0];
}

const Panel *panel_at(size_t index) { return index < sizeof(kPanels) / sizeof(kPanels[0]) ? &kPanels[index] : nullptr; }

const Panel *find_panel(const char *id) {
  for (const Panel &panel : kPanels)
    if (std::strcmp(panel.id, id) == 0)
      return &panel;
  return nullptr;
}

uint8_t rotation_for(const Panel &panel, bool portrait, bool upside_down) {
  const bool native_portrait = panel.height > panel.width;
  return (native_portrait == portrait ? 0 : 1) + (upside_down ? 2 : 0);
}

} // namespace pf
