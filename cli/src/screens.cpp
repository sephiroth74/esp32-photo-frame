// Command "screens": the PNGs of all the screens, drawn by the same code as on the board.
#include "commands.h"
#include "photoframe/screens.h"
#include <filesystem>
#include <iostream>

namespace fs = std::filesystem;
using namespace pf;

namespace {

struct Example {
  const char *name;
  Screen screen;
  Link link;
  Problem problem;
  uint8_t badges;
  bool converts = true;
  bool cable = false;
};

const Example kExamples[] = {
    {"1-welcome", Screen::Welcome, Link::Hotspot, Problem::None, 0},
    {"2-photo", Screen::Photo, Link::Home, Problem::None, 0},
    {"2-photo-icons", Screen::Photo, Link::Home, Problem::None, kBadgeBattery | kBadgeWifi},
    {"2-photo-icon-drive", Screen::Photo, Link::Home, Problem::None, kBadgeDrive},
    {"2-photo-icon-sd", Screen::Photo, Link::Home, Problem::None, kBadgeCard},
    {"3-connect", Screen::Connect, Link::Home, Problem::None, 0},
    {"3-connect-with-cable", Screen::Connect, Link::Home, Problem::None, 0, true, true},
    {"3-connect-without-home-wifi", Screen::Connect, Link::HotspotHomeLost, Problem::None, 0},
    {"4-no-photos", Screen::NoPhotos, Link::Home, Problem::None, 0},
    {"5-problem-sd-01", Screen::Problem, Link::Home, Problem::CardMissing, 0},
    {"5-problem-sd-02", Screen::Problem, Link::Home, Problem::CardUnreadable, 0},
    {"5-problem-img-01", Screen::Problem, Link::Home, Problem::PhotosUnreadable, 0},
    {"5-problem-img-01-prepared-only", Screen::Problem, Link::Home, Problem::PhotosUnreadable, 0, false},
    {"5-problem-net-01", Screen::Problem, Link::Home, Problem::Network, 0},
    {"5-problem-drv-01", Screen::Problem, Link::Home, Problem::DriveLogin, 0},
    {"5-problem-drv-02", Screen::Problem, Link::Home, Problem::DriveUnreachable, 0},
    {"5-problem-sys-01", Screen::Problem, Link::Home, Problem::Internal, 0},
    {"6-battery", Screen::Battery, Link::Home, Problem::None, 0},
    {"7-confirm-reset", Screen::ConfirmReset, Link::Home, Problem::None, 0},
};

// Any landscape, in place of a real photo. variant changes the colors and the position of things.
void draw_scene(const Panel &panel, const RenderOptions &options, Size size, int variant, Frame &frame) {
  Renderer renderer;
  if (renderer.begin(panel, size, options, frame) != Status::Ok)
    return;
  std::vector<uint8_t> row(size_t(size.w) * 3);
  const float aspect = float(size.w) / size.h, house = variant ? 0.80f : 0.16f, sun_x = variant ? 0.22f : 0.80f;
  for (int y = 0; y < size.h; y++) {
    const float v = float(y) / size.h;
    for (int x = 0; x < size.w; x++) {
      const float u = float(x) / size.w;
      const float far = 0.52f - 0.10f * std::sin(u * 5.0f + variant * 2.0f) - 0.04f * std::sin(u * 13.0f);
      const float near = 0.74f - 0.07f * std::sin(u * 4.0f + 2.0f);
      const float hx = (u - house) * aspect, roof = 0.56f + std::fabs(hx) * 0.8f;
      float c[3] = {120 + 130 * v, 170 + 40 * v, 235 - 60 * v};
      if (variant)
        c[0] = 235, c[1] = 130 + 110 * v, c[2] = 90 + 60 * v;
      if (std::hypot((u - sun_x) * aspect, v - 0.24f) < 0.09f)
        c[0] = 255, c[1] = 236, c[2] = 150;
      if (v > far)
        c[0] = 95, c[1] = 120, c[2] = 150 - 60 * v;
      if (v > near)
        c[0] = 70 + 90 * (v - near), c[1] = 125 - 60 * (v - near), c[2] = 50;
      if (v < 0.80f && v > 0.64f && std::fabs(hx) < 0.10f)
        c[0] = 240, c[1] = 232, c[2] = 215;
      if (v > roof && v <= 0.67f && std::fabs(hx) < 0.135f)
        c[0] = 190, c[1] = 50, c[2] = 40;
      if (v < 0.80f && v > 0.71f && std::fabs(hx) < 0.025f)
        c[0] = 90, c[1] = 60, c[2] = 40;
      for (int k = 0; k < 3; k++)
        row[x * 3 + k] = uint8_t(c[k]);
    }
    renderer.push(row.data());
  }
}

void sample_photo(const Panel &panel, uint8_t rotation, Frame &frame, const Rect &room = {}) {
  RenderOptions options;
  options.rotation = rotation;
  options.room = room;
  draw_scene(panel, options, panel.viewer(rotation), 0, frame);
}

void sample_other_way(const Panel &panel, uint8_t rotation, Fit fit, Frame &frame) {
  const Size view = panel.viewer(rotation);
  const Size photo = view.w < view.h ? Size{1200, 900} : Size{900, 1200};
  RenderOptions options;
  options.rotation = rotation;
  if (fit == Fit::Whole)
    options.dest = contain_rect(view, photo);
  for (int i = 0; i < (fit == Fit::Pair ? 2 : 1); i++) {
    if (fit == Fit::Pair)
      options.dest = pair_slot(view, i, pair_gap(panel));
    draw_scene(panel, options, photo, i, frame);
  }
}

} // namespace

int command_screens(const Args &args) {
  const Panel *panel = find_panel(args.get("panel", "GDEP073E01").c_str());
  if (!panel) {
    std::cerr << "Unknown panel\n";
    return 2;
  }
  const fs::path folder = args.get("output", "screens");
  const std::string locale = args.get("locale", "en");
  const uint8_t rotation = rotation_for(*panel, args.get("orientation", "portrait") == "portrait");
  fs::create_directories(folder);

  bool ok = true;
  for (const Example &e : kExamples) {
    Frame frame;
    if (frame.create(*panel) != Status::Ok)
      return 1;
    const bool hotspot = e.link != Link::Home;
    ScreenContent content;
    content.locale = locale.c_str();
    content.link = e.link;
    content.problem = e.problem;
    content.converts = e.converts;
    content.network = "PhotoFrame-A7";
    content.password = "k7m2-p9xd";
    content.url = "http://192.168.1.87/?c=482913";
    content.address = hotspot ? "192.0.2.1" : "photoframe-a7.local";
    content.home_network = locale == "it" ? "Casa Rossi" : "Smith Home";
    content.code = "482913";
    content.until_hour = 14;
    content.until_minute = 40;
    StatusBar &status = content.status;
    status.battery = e.screen == Screen::Battery ? 3 : 78;
    status.usb = e.cable;
    if (e.screen != Screen::Welcome) { // before setup neither the time nor the WiFi is known
      status.date = {2026, 12, 31, 4}, status.hour = 14, status.minute = 30;
      const bool wifi_off = e.screen == Screen::Battery || e.screen == Screen::ConfirmReset;
      status.wifi = wifi_off ? -1 : e.link == Link::HotspotHomeLost || e.problem == Problem::Network ? 0 : 2;
    }
    if (e.screen == Screen::Photo) {
      sample_photo(*panel, rotation, frame);
      draw_badges(e.badges, *panel, rotation, frame);
    } else if (!draw_screen(e.screen, content, *panel, rotation, frame)) {
      std::cerr << e.name << ": something does not fit\n";
      ok = false;
    }
    const fs::path file = folder / (std::string(e.name) + ".png");
    if (!write_png(file, frame, *panel, rotation)) {
      std::cerr << "Cannot write " << file << "\n";
      return 1;
    }
  }
  const std::pair<const char *, Fit> fits[] = {{"cropped", Fit::Crop}, {"whole", Fit::Whole}, {"pair", Fit::Pair}};
  for (const auto &[name, fit] : fits) {
    Frame frame;
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_other_way(*panel, rotation, fit, frame);
    ok &= write_png(folder / ("2-photo-other-way-" + std::string(name) + ".png"), frame, *panel, rotation);
  }
  {
    Frame frame;
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_photo(*panel, rotation, frame);
    PhotoOverlay overlay;
    overlay.locale = locale.c_str();
    overlay.bar = Bar::Status;
    overlay.status.date = {2026, 12, 31, 4};
    overlay.status.hour = 14;
    overlay.status.minute = 30;
    overlay.status.wifi = 3;
    overlay.status.battery = 78;
    overlay.labels.first = label_for(locale == "it" ? "Casa in collina.jpg" : "House on the hill.jpg", {2025, 8, 14, 0});
    ok &= draw_photo_overlay(overlay, *panel, rotation, frame);
    ok &= write_png(folder / "2-photo-bar-and-text.png", frame, *panel, rotation);
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_photo(*panel, rotation, frame);
    overlay.bar_size = BarSize::Small;
    overlay.bar_at_bottom = true;
    ok &= draw_photo_overlay(overlay, *panel, rotation, frame);
    ok &= write_png(folder / "2-photo-small-bar.png", frame, *panel, rotation);
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_other_way(*panel, rotation, Fit::Pair, frame);
    overlay.bar = Bar::None;
    overlay.status.badges = kBadgeBattery;
    overlay.pair = true;
    overlay.labels.second = label_for(locale == "it" ? "Dopo il temporale.jpg" : "After the storm.jpg", {2025, 9, 2, 0});
    ok &= draw_photo_overlay(overlay, *panel, rotation, frame);
    ok &= write_png(folder / "2-photo-pair-and-text.png", frame, *panel, rotation);
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_photo(*panel, rotation, frame, room_beside_day_bar(*panel, rotation, true));
    overlay = {};
    overlay.locale = locale.c_str();
    overlay.bar = Bar::Day;
    overlay.bar_at_bottom = true;
    overlay.status.date = {2026, 12, 31, 4};
    overlay.weather = {Sky::PartlyCloudy, 11, 4};
    ok &= draw_photo_overlay(overlay, *panel, rotation, frame);
    ok &= write_png(folder / "2-photo-day-bar.png", frame, *panel, rotation);
  }
  std::cout << std::size(kExamples) + std::size(fits) + 4 << " screens in " << folder.string() << "\n";
  return ok ? 0 : 1;
}
