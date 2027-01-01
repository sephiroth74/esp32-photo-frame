// The screens on every panel, in both languages and in every rotation: nothing may go past the edges.
#include "pf_strings.h"
#include "photoframe/screens.h"
#include "test_util.h"

using namespace pf;

static ScreenContent sample(const char *locale, Link link) {
  ScreenContent c;
  c.locale = locale;
  c.link = link;
  c.network = "PhotoFrame-A7";
  c.password = "k7m2-p9xd";
  c.url = "http://192.168.100.187/?c=482913";
  c.address = link == Link::Home ? "photoframe-a7.local" : "192.168.4.1";
  c.home_network = "Fibra-Casa-Bianchi-5GHz-Ospiti99"; // 32 characters, the maximum for a WiFi network
  c.code = "482913";
  c.until_hour = 12;
  c.until_minute = 58;
  c.status.date = {2026, 5, 28, 3}; // the widest case: all the icons, cable plugged in, three-digit battery
  c.status.hour = 12;
  c.status.minute = 48;
  c.status.wifi = link == Link::Home ? 2 : 0;
  c.status.battery = 100;
  c.status.usb = true;
  c.status.badges = kBadgeBattery | kBadgeWifi | kBadgeDrive | kBadgeCard;
  return c;
}

static void check(const ScreenContent &c, Screen screen, const Panel &panel, uint8_t rotation) {
  Frame frame;
  CHECK(frame.create(panel) == Status::Ok);
  const bool ok = draw_screen(screen, c, panel, rotation, frame);
  CHECK_MSG(ok, "%s %s screen %d, problem %d, network %d, rotation %d", panel.id, c.locale, int(screen), int(c.problem),
            int(c.link), rotation);
  // Safety border: the wooden frame covers a few millimetres.
  const int edge = panel.ppi * 30 / 254;
  int dirty = 0, inked = 0;
  for (int y = 0; y < frame.height(); y++)
    for (int x = 0; x < frame.width(); x++)
      if (frame.get(x, y) != kWhite) {
        inked++;
        dirty += x < edge || y < edge || x >= frame.width() - edge || y >= frame.height() - edge;
      }
  CHECK_MSG(dirty == 0 && inked > 1000, "%d pixels on the border, %d in total", dirty, inked);
}

int main() {
  for (size_t p = 0; const Panel *panel = panel_at(p); p++) {
    // Every character of the texts must exist in the fonts.
    const FontSet &fonts = fonts_for(panel->ppi);
    for (const char *locale : {"it", "en"})
      for (int i = 0; i < kTextCount; i++)
        for (const char *s = texts_for(locale)[i]; *s;) {
          const uint32_t c = next_codepoint(s);
          for (const Font *font : {fonts.title, fonts.body, fonts.small}) {
            bool found = false;
            font->glyph(c, &found);
            CHECK_MSG(found, "missing U+%04X", unsigned(c));
          }
        }
    for (const char *locale : {"it", "en"})
      for (uint8_t rotation = 0; rotation < 4; rotation++) {
        check(sample(locale, Link::Hotspot), Screen::Welcome, *panel, rotation);
        for (Link link : {Link::Home, Link::Hotspot, Link::HotspotHomeLost})
          for (bool card : {true, false}) {
            ScreenContent c = sample(locale, link);
            c.card = card;
            check(c, Screen::Connect, *panel, rotation);
            check(c, Screen::NoPhotos, *panel, rotation);
            c.until_hour = -1;
            check(c, Screen::Connect, *panel, rotation);
            for (const char *home : {"", "WWWWWWWWWWWWWWWWWWWWWWWWWWWWWWWW", "Casa 🏠"}) {
              c.home_network = home;
              check(c, Screen::NoPhotos, *panel, rotation);
            }
          }
        for (int i = 1; i <= int(Problem::Internal); i++) {
          ScreenContent c = sample(locale, Link::Home);
          c.problem = Problem(i);
          check(c, Screen::Problem, *panel, rotation);
          c.converts = false;
          check(c, Screen::Problem, *panel, rotation);
        }
        check(sample(locale, Link::Home), Screen::Battery, *panel, rotation);
        check(sample(locale, Link::Home), Screen::ConfirmReset, *panel, rotation);
      }
  }

  // Texts over the photo, with a name that is too long and accented letters right where it gets cut.
  for (size_t p = 0; const Panel *panel = panel_at(p); p++)
    for (uint8_t rotation = 0; rotation < 4; rotation++)
      for (const char *name : {"", "Mare", "àèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòùàèìòù"})
        for (bool bar : {false, true})
          for (const char *locale : {"it", "en"}) {
            PhotoOverlay o;
            o.locale = locale;
            o.bar = bar;
            o.status = sample(locale, Link::Home).status;
            for (bool pair : {false, true}) {
              o.pair = pair;
              o.labels.first = label_for(name, {2025, 8, 14, 0});
              o.labels.second = pair ? label_for(name, {2024, 12, 31, 0}) : PhotoLabel{};
              Frame frame;
              CHECK(frame.create(*panel) == Status::Ok);
              frame.fill(kBlack);
              CHECK(draw_photo_overlay(o, *panel, rotation, frame));
              // Each text in its place: white just inside the corner of the box, black around it.
              const Size view = panel->viewer(rotation);
              const int mm = panel->ppi * 10 / 254, margin = (panel->ppi * 30 + 127) / 254;
              for (int i = 0; i <= int(pair); i++) {
                const Rect area = pair ? pair_slot(view, i, pair_gap(*panel)) : Rect{0, 0, view.w, view.h};
                const int x = area.x + margin + 3 * mm, y = area.y + area.h - margin;
                const auto at = [&](int px, int py) {
                  const Point p = to_native({px, py}, panel->native(), rotation);
                  return frame.get(p.x, p.y);
                };
                CHECK_MSG(at(x, y - mm / 2) == kWhite && at(x, y + mm) == kBlack && at(area.x + mm, y - mm) == kBlack,
                          "%s, rotation %d, bar %d, pair %d, text %d: %d %d %d", panel->id, rotation, bar, pair, i, at(x, y - mm / 2),
                          at(x, y + mm), at(area.x + mm, y - mm));
                CHECK(at(area.x + area.w - 1, y - mm) == kBlack);
              }
            }
          }

  char qr[160];
  wifi_qr("Casa; di \"Anna\"", "a\\b:c,d", qr, sizeof(qr));
  CHECK(std::string(qr) == "WIFI:T:WPA;S:Casa\\; di \\\"Anna\\\";P:a\\\\b\\:c\\,d;;");
  CHECK(texts_for("de") == nullptr);
  ScreenContent unknown = sample("de", Link::Home);
  Frame frame;
  CHECK(frame.create(*panel_at(0)) == Status::Ok && !draw_screen(Screen::Battery, unknown, *panel_at(0), 0, frame));
  return test_result();
}
