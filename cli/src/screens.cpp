// Comando "screens": i PNG di tutte le schermate, disegnate con lo stesso codice della board.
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
};

const Example kExamples[] = {
    {"1-benvenuto", Screen::Welcome, Link::Hotspot, Problem::None, 0},
    {"2-foto", Screen::Photo, Link::Home, Problem::None, 0},
    {"2-foto-icone", Screen::Photo, Link::Home, Problem::None, kBadgeBattery | kBadgeWifi},
    {"2-foto-icona-drive", Screen::Photo, Link::Home, Problem::None, kBadgeDrive},
    {"2-foto-icona-sd", Screen::Photo, Link::Home, Problem::None, kBadgeCard},
    {"3-collegati", Screen::Connect, Link::Home, Problem::None, 0},
    {"3-collegati-senza-wifi-di-casa", Screen::Connect, Link::HotspotHomeLost, Problem::None, 0},
    {"4-nessuna-foto", Screen::NoPhotos, Link::Home, Problem::None, 0},
    {"5-problema-sd-01", Screen::Problem, Link::Home, Problem::CardMissing, 0},
    {"5-problema-sd-02", Screen::Problem, Link::Home, Problem::CardUnreadable, 0},
    {"5-problema-img-01", Screen::Problem, Link::Home, Problem::PhotosUnreadable, 0},
    {"5-problema-net-01", Screen::Problem, Link::Home, Problem::Network, 0},
    {"5-problema-drv-01", Screen::Problem, Link::Home, Problem::DriveLogin, 0},
    {"5-problema-drv-02", Screen::Problem, Link::Home, Problem::DriveUnreachable, 0},
    {"5-problema-sys-01", Screen::Problem, Link::Home, Problem::Internal, 0},
    {"6-batteria", Screen::Battery, Link::Home, Problem::None, 0},
    {"7-conferma-reset", Screen::ConfirmReset, Link::Home, Problem::None, 0},
};

// Un paesaggio qualsiasi, al posto di una foto vera. variant cambia colori e posizione delle cose.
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

void sample_photo(const Panel &panel, uint8_t rotation, Frame &frame) {
  RenderOptions options;
  options.rotation = rotation;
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
      options.dest = pair_slot(view, i, panel.ppi * 20 / 254);
    draw_scene(panel, options, photo, i, frame);
  }
}

} // namespace

int command_screens(const Args &args) {
  const Panel *panel = find_panel(args.get("panel", "GDEP073E01").c_str());
  if (!panel) {
    std::cerr << "Pannello sconosciuto\n";
    return 2;
  }
  const fs::path folder = args.get("output", "schermate");
  const std::string locale = args.get("locale", "it");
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
    content.network = "PhotoFrame-A7";
    content.password = "k7m2-p9xd";
    content.url = "http://192.168.1.87/?c=482913";
    content.address = hotspot ? "192.168.4.1" : "photoframe-a7.local";
    content.home_network = "Casa Rossi";
    content.code = "482913";
    content.until_hour = 14;
    content.until_minute = 40;
    StatusBar &status = content.status;
    status.battery = e.screen == Screen::Battery ? 3 : 78;
    if (e.screen != Screen::Welcome) { // prima della configurazione non si conoscono né l'ora né il WiFi
      status.date = {2026, 12, 31, 4}, status.hour = 14, status.minute = 30;
      const bool wifi_off = e.screen == Screen::Battery || e.screen == Screen::ConfirmReset;
      status.wifi = wifi_off ? -1 : e.link == Link::HotspotHomeLost || e.problem == Problem::Network ? 0 : 2;
    }
    if (e.screen == Screen::Photo) {
      sample_photo(*panel, rotation, frame);
      draw_badges(e.badges, *panel, rotation, frame);
    } else if (!draw_screen(e.screen, content, *panel, rotation, frame)) {
      std::cerr << e.name << ": qualcosa non ci sta\n";
      ok = false;
    }
    const fs::path file = folder / (std::string(e.name) + ".png");
    if (!write_png(file, frame, *panel, rotation)) {
      std::cerr << "Non riesco a scrivere " << file << "\n";
      return 1;
    }
  }
  const std::pair<const char *, Fit> fits[] = {{"ritagliata", Fit::Crop}, {"intera", Fit::Whole}, {"coppia", Fit::Pair}};
  for (const auto &[name, fit] : fits) {
    Frame frame;
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_other_way(*panel, rotation, fit, frame);
    ok &= write_png(folder / ("2-foto-verso-opposto-" + std::string(name) + ".png"), frame, *panel, rotation);
  }
  {
    Frame frame;
    if (frame.create(*panel) != Status::Ok)
      return 1;
    sample_photo(*panel, rotation, frame);
    PhotoOverlay overlay;
    overlay.locale = locale.c_str();
    overlay.bar = true;
    overlay.status.date = {2026, 12, 31, 4};
    overlay.status.hour = 14;
    overlay.status.minute = 30;
    overlay.status.wifi = 3;
    overlay.status.battery = 78;
    overlay.taken = {2025, 8, 14, 0};
    overlay.name = "Casa in collina";
    ok &= draw_photo_overlay(overlay, *panel, rotation, frame);
    ok &= write_png(folder / "2-foto-barra-e-testo.png", frame, *panel, rotation);
  }
  std::cout << std::size(kExamples) + std::size(fits) + 1 << " schermate in " << folder.string() << "\n";
  return ok ? 0 : 1;
}
