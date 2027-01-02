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
  c.address = link == Link::Home ? "photoframe-a7.local" : "192.0.2.1";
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
            c.drive = true;
            check(c, Screen::NoPhotos, *panel, rotation);
            c.status.usb = false; // without the cable the time when it closes is written
            check(c, Screen::Connect, *panel, rotation);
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
        for (int kind = 0; kind < 9; kind++) // no bar, normal or small, at the top or at the bottom; the day, also on a .pfr1 file
          for (const char *locale : {"it", "en"}) {
            PhotoOverlay o;
            o.locale = locale;
            const bool day = kind > 4, bar = kind > 0 && !day, small = kind == 2 || kind == 4, low = day ? kind % 2 == 0 : kind > 2;
            o.prepared = kind > 6;
            o.bar = day ? Bar::Day : bar ? Bar::Status : Bar::None, o.bar_size = small ? BarSize::Small : BarSize::Normal, o.bar_at_bottom = low;
            o.status = sample(locale, Link::Home).status;
            for (bool pair : {false, true}) {
              o.pair = pair;
              o.labels.first = label_for(name, {2025, 8, 14, 0});
              o.labels.second = pair ? label_for(name, {2024, 12, 31, 0}) : PhotoLabel{};
              Frame frame;
              CHECK(frame.create(*panel) == Status::Ok);
              frame.fill(kBlack);
              CHECK(draw_photo_overlay(o, *panel, rotation, frame));
              // Each text in its place, without covering the bar or the icons.
              const Size view = panel->viewer(rotation);
              const int margin = (panel->ppi * 30 + 127) / 254, bar_height = bar ? (panel->ppi * (small ? 53 : 82) + 127) / 254 : day ? day_bar_height(*panel) : 0;
              const Rect whole = day && !o.prepared ? room_beside_day_bar(*panel, rotation, low) : Rect{0, 0, view.w, view.h};
              const auto at = [&](int px, int py) {
                const Point p = to_native({px, py}, panel->native(), rotation);
                return frame.get(p.x, p.y);
              };
              for (int place = 0; place < kLabelPlaceCount; place++) {
                o.place = LabelPlace(place);
                frame.fill(kBlack);
                CHECK(draw_photo_overlay(o, *panel, rotation, frame));
                const int badges = bar ? 0 : draw_badges(o.status.badges, *panel, rotation, frame, low ? bar_height : 0);
                for (int i = 0; i <= int(pair); i++) {
                  const Rect area = pair ? pair_slot(whole, i, pair_gap(*panel)) : whole;
                  const bool top = place >= 3, last = i == int(pair);
                  // The row in the middle of the box border: from there, its left and right ends are found.
                  const int y = top ? area.y + margin + (!low && area.y == 0 ? bar_height : 0) + 2
                                    : area.y + area.h - (low && area.y + area.h == view.h ? bar_height : 0) - margin - 3;
                  const int end = area.x + area.w - (last && !top ? badges : 0);
                  int from = area.x, to = end - 1;
                  while (from < to && at(from, y) == kBlack)
                    from++;
                  while (from < to && at(to, y) == kBlack)
                    to--;
                  const int left = from - area.x, right = end - 1 - to, corner = panel->ppi * 20 / 254;
                  const int column = place % 3;
                  CHECK_MSG(from < to && left >= margin && right >= margin && (column != 0 || left <= margin + corner) &&
                                (column != 2 || right <= margin + corner) && (column != 1 || std::abs(left - right) <= 1),
                            "%s, rotation %d, kind of bar %d, pair %d, text %d, place %d: %d %d", panel->id, rotation, kind, pair, i, place, left, right);
                }
              }
            }
          }

  // The bar with the day and the weather, with the widest texts. Nothing goes past its edges, and the photo stays outside.
  for (size_t p = 0; const Panel *panel = panel_at(p); p++)
    for (uint8_t rotation = 0; rotation < 4; rotation++)
      for (const char *locale : {"it", "en"})
        for (int month = 1; month <= 12; month++)
          for (int sky = 0; sky <= int(Sky::Storm); sky++)
            for (bool low : {false, true}) {
              PhotoOverlay o;
              o.locale = locale, o.bar = Bar::Day, o.bar_at_bottom = low;
              o.status.date = {2026, month, 28, (month + sky) % 7};
              o.weather.sky = Sky(sky), o.weather.high = -28, o.weather.low = -38;
              Frame frame;
              CHECK(!o.empty() && frame.create(*panel) == Status::Ok);
              frame.fill(kBlack);
              CHECK_MSG(draw_photo_overlay(o, *panel, rotation, frame), "%s %s month %d sky %d", panel->id, locale, month, sky);
              const Size view = panel->viewer(rotation);
              const int height = (panel->ppi * 160 + 127) / 254, edge = panel->ppi * 30 / 254;
              int dirty = 0, inked = 0, lost = 0;
              for (int y = 0; y < view.h; y++)
                for (int x = 0; x < view.w; x++) {
                  const Point n = to_native({x, y}, panel->native(), rotation);
                  const bool ink = frame.get(n.x, n.y) != kWhite, in_bar = low ? y >= view.h - height : y < height;
                  const int inside = low ? y - (view.h - height) : y;
                  lost += !in_bar && !ink;
                  inked += in_bar && ink;
                  dirty += in_bar && ink && (x < edge || x >= view.w - edge || inside < 2 || inside >= height - 2);
                }
              CHECK_MSG(dirty == 0 && lost == 0 && inked > 200, "%d pixels on the border, %d of the photo, %d in the bar", dirty, lost, inked);
            }

  { // without the date there would be nothing to write
    PhotoOverlay o;
    o.bar = Bar::Day, o.weather = {Sky::Clear, 20, 10};
    Frame frame;
    CHECK(frame.create(*panel_at(0)) == Status::Ok);
    frame.fill(kBlack);
    CHECK(draw_photo_overlay(o, *panel_at(0), 0, frame) && frame.get(5, 5) == kBlack);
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
