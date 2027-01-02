#include "photoframe/screens.h"
#include "pf_strings.h"
#include "photoframe/render.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pf {

namespace {

constexpr size_t kTextSize = 200;

struct Item {
  enum Kind : uint8_t { Paragraph, Rule, Fields, Code } kind;
  int gap; // space above, in tenths of a millimetre
  const Font *font = nullptr;
  uint8_t ink = kBlack;
  char text[kTextSize] = {};
};

class Layout {
public:
  Layout(const ScreenContent &content, const Panel &panel, uint8_t rotation, Frame &frame)
      : content_(content), canvas_(frame, rotation), fonts_(fonts_for(panel.ppi)), ppi_(panel.ppi),
        texts_(texts_for(content.locale ? content.locale : default_locale())),
        accent_(panel.mode == ColorMode::SixColor ? kBlue : kBlack), date_(content.status.date) {}

  bool valid() const { return texts_ != nullptr; }
  void alert() { accent_ = canvas_.has_color() ? kRed : kBlack; }

  // Text with {button}, {time} and {minutes} replaced.
  void paragraph(Text text, const Font &font, int gap, bool footer = false) {
    Item &item = add(Item::Paragraph, gap, footer);
    item.font = &font;
    expand(texts_[int(text)], item.text);
  }
  void literal(const char *text, const Font &font, int gap) {
    Item &item = add(Item::Paragraph, gap, false);
    item.font = &font;
    std::snprintf(item.text, sizeof(item.text), "%s", text);
  }
  void title(Text text) {
    paragraph(text, *fonts_.title, 0);
    add(Item::Rule, 25, false);
  }
  void item(Item::Kind kind, int gap) { add(kind, gap, false); }
  void qr(const char *text) { qr_ = text; }
  void icon(Icon icon, bool warning) {
    has_icon_ = true;
    icon_ = icon;
    warning_ = warning;
  }

  const FontSet &fonts() const { return fonts_; }
  // The home WiFi name may contain emoji or other alphabets that the fonts do not have, or be too long.
  bool can_name_home() const {
    bool found = content_.home_network[0] != '\0';
    for (const char *s = content_.home_network; *s && found;)
      fonts_.body->glyph(next_codepoint(s), &found);
    return found && text_width(content_.home_network, *fonts_.body) <= mm10(600);
  }
  bool draw() {
    top_ = mm10(45);
    status_bar(top_, BarSize::Normal);
    top_ += mm10(kBars[0].size + kBars[0].space) + line();
    return canvas_.width() >= canvas_.height() ? landscape() : portrait();
  }

  // White band with the status bar, over the photo.
  int photo_bar_height(BarSize size) const {
    const BarLook &look = kBars[int(size)];
    return mm10(look.edge + look.size + look.space);
  }
  bool photo_bar(BarSize size, bool at_bottom) {
    const int height = photo_bar_height(size), top = at_bottom ? canvas_.height() - height : 0;
    canvas_.fill({0, top, canvas_.width(), height}, kWhite);
    status_bar(at_bottom ? canvas_.height() - mm10(kBars[int(size)].edge + kBars[int(size)].size) : mm10(kBars[int(size)].edge), size, at_bottom);
    return done();
  }

  // White band with the day on the left and the weather on the right.
  bool day_bar(const Weather &weather, int height, bool at_bottom) {
    const int top = at_bottom ? canvas_.height() - height : 0, middle = top + height / 2;
    const int margin = mm10(60), gap = mm10(22);
    canvas_.fill({0, top, canvas_.width(), height}, kWhite);
    char day[8], month[40], weekday[40];
    std::snprintf(day, sizeof(day), "%d", date_.day);
    word(texts_[int(Text::day_months)], date_.month - 1, month, sizeof(month));
    word(texts_[int(Text::day_weekdays)], date_.weekday, weekday, sizeof(weekday));
    int left = margin;
    left += canvas_.text(left, middle + tall(*fonts_.code) / 2, day, *fonts_.code, kBlack) + gap;
    left += two_lines(left, middle, month, weekday);
    if (weather.sky != Sky::Unknown) {
      static constexpr Icon kIcons[] = {Icon::Sun, Icon::SunCloud, Icon::Clouds, Icon::Fog, Icon::Rain, Icon::Snow, Icon::Storm};
      static constexpr Text kNames[] = {Text::sky_clear, Text::sky_partly_cloudy, Text::sky_cloudy, Text::sky_fog,
                                        Text::sky_rain, Text::sky_snow, Text::sky_storm};
      const int kind = int(weather.sky) - 1, size = mm10(110);
      char degrees[32];
      std::snprintf(degrees, sizeof(degrees), "%d° / %d°", weather.high, weather.low);
      const char *name = texts_[int(kNames[kind])];
      const int wide = std::max(text_width(degrees, *fonts_.strong), text_width(name, *fonts_.small));
      int right = canvas_.width() - margin - wide;
      two_lines(right, middle, degrees, name);
      right -= size + mm10(18);
      canvas_.icon(kIcons[kind], right, middle - size / 2, size);
      canvas_.fill({(left + right) / 2, middle - mm10(45), line(), mm10(90)}, kBlack);
      fits_ &= right - left >= 2 * gap;
    }
    return done();
  }

  // White box at one side of the area: date taken and name, shortened if needed.
  void photo_caption(const PhotoLabel &label, const Rect &area, LabelPlace place) {
    const Font &font = *fonts_.small;
    char text[kTextSize] = {}, date[40] = {}, name[PhotoLabel::kMostName];
    if (label.taken.year > 0) {
      char whole[kTextSize] = {};
      date_ = label.taken;
      expand(texts_[int(Text::photo_date)], whole);
      std::snprintf(date, sizeof(date), "%s", whole);
    }
    writable(label.name, font, name);
    std::snprintf(text, sizeof(text), "%s%s%s", date, date[0] && name[0] ? " · " : "", name);
    if (!text[0])
      return;
    const int margin = mm10(30), pad = mm10(15), room = area.w - 2 * margin - 2 * pad;
    if (text_width(text, font) > room) {
      const int dots = text_width("…", font);
      const char *end = text, *last = text;
      while (*end && text_width(text, font, int(end - text)) + dots <= room) {
        last = end;
        next_codepoint(end);
      }
      std::snprintf(text + (last - text), 4, "…");
    }
    const int w = text_width(text, font) + 2 * pad, h = font.line_height + 2 * mm10(8), free = area.w - 2 * margin - w;
    const int x = area.x + margin + free * (int(place) % 3) / 2; // left, center, right
    const int y = place >= LabelPlace::TopLeft ? area.y + margin : area.y + area.h - margin - h;
    canvas_.round_rect({x, y, w, h}, mm10(20), kWhite);
    canvas_.text(x + pad, y + mm10(8) + font.ascent, text, font, kBlack);
  }

private:
  int mm10(int tenths) const { return (tenths * ppi_ + 127) / 254; }

  static int tall(const Font &font) { return -font.glyph('0').top; } // height of the digits
  // A strong line with a small one below. Returns the width.
  int two_lines(int x, int middle, const char *above, const char *below) {
    const Font &strong = *fonts_.strong, &small = *fonts_.small;
    const int space = mm10(20), top = middle - (tall(strong) + space + tall(small)) / 2;
    const int first = canvas_.text(x, top + tall(strong), above, strong, kBlack);
    return std::max(first, canvas_.text(x, top + tall(strong) + space + tall(small), below, small, kBlack));
  }

  Item &add(Item::Kind kind, int gap, bool footer) {
    Item &item = footer ? footer_ : items_[count_ < kMaxItems ? count_++ : kMaxItems - 1];
    item.kind = kind;
    item.gap = gap;
    has_footer_ |= footer;
    return item;
  }

  void format_time(int h, int m, char *out, size_t size) const {
    if (std::strcmp(content_.locale ? content_.locale : default_locale(), "en") == 0)
      std::snprintf(out, size, "%d:%02d %s", h % 12 ? h % 12 : 12, m, h < 12 ? "AM" : "PM");
    else
      std::snprintf(out, size, "%d:%02d", h, m);
  }

  // The name without emoji and other symbols that the font does not have. Empty if it has letters of other alphabets: what
  // is left would mean nothing.
  static void writable(const char *name, const Font &font, char *out) {
    char *const start = out;
    while (*name) {
      const char *from = name;
      const uint32_t code = next_codepoint(name);
      bool found = false;
      font.glyph(code, &found);
      if (found) {
        if (out > start || code != ' ') {
          std::memcpy(out, from, size_t(name - from));
          out += name - from;
        }
        continue;
      }
      const bool symbol = (code >= 0x300 && code < 0x370) || (code >= 0x2000 && code < 0x2C00) || (code >= 0xFE00 && code < 0xFE10) || code >= 0x1F000;
      if (!symbol) {
        out = start;
        break;
      }
    }
    while (out > start && out[-1] == ' ')
      out--;
    *out = 0;
  }

  // Word number index of a space-separated list.
  static void word(const char *list, int index, char *out, size_t size) {
    for (; index > 0 && *list; list++)
      index -= *list == ' ';
    size_t n = 0;
    for (; *list && *list != ' ' && n + 1 < size; list++)
      out[n++] = *list;
    out[n] = '\0';
  }

  void expand(const char *in, char *out) const {
    char *end = out + kTextSize - 1;
    while (*in && out < end) {
      char value[kTextSize] = {};
      const char *close = *in == '{' ? std::strchr(in, '}') : nullptr;
      if (!close) {
        *out++ = *in++;
        continue;
      }
      if (std::strncmp(in, "{button}", 8) == 0) {
        std::snprintf(value, sizeof(value), "%s", content_.button);
      } else if (std::strncmp(in, "{address}", 9) == 0) {
        std::snprintf(value, sizeof(value), "%s", content_.address);
      } else if (std::strncmp(in, "{home}", 6) == 0) {
        size_t n = 0; // the network name stays on one line
        for (const char *s = content_.home_network; *s && n + 2 < sizeof(value); s++) {
          if (*s == ' ')
            value[n++] = '\xC2';
          value[n++] = *s == ' ' ? '\xA0' : *s;
        }
      } else if (std::strncmp(in, "{minutes}", 9) == 0) {
        std::snprintf(value, sizeof(value), "%d", content_.minutes);
      } else if (std::strncmp(in, "{until}", 7) == 0) {
        format_time(content_.until_hour, content_.until_minute, value, sizeof(value));
      } else if (std::strncmp(in, "{time}", 6) == 0) {
        format_time(content_.status.hour, content_.status.minute, value, sizeof(value));
      } else if (std::strncmp(in, "{day}", 5) == 0) {
        std::snprintf(value, sizeof(value), "%d", date_.day);
      } else if (std::strncmp(in, "{year}", 6) == 0) {
        std::snprintf(value, sizeof(value), "%d", date_.year);
      } else if (std::strncmp(in, "{weekday}", 9) == 0) {
        word(texts_[int(Text::status_weekdays)], date_.weekday, value, sizeof(value));
      } else if (std::strncmp(in, "{month}", 7) == 0) {
        word(texts_[int(Text::status_months)], date_.month - 1, value, sizeof(value));
      } else if (std::strncmp(in, "{date}", 6) == 0) {
        char date[kTextSize];
        expand(texts_[int(Text::status_date)], date);
        std::snprintf(value, sizeof(value), "%s", date);
      }
      for (const char *v = value; *v && out < end;)
        *out++ = *v++;
      in = close + 1;
    }
    *out = '\0';
  }

  // Label and value table with the frame's network.
  struct FieldSizes {
    int label, value, total;
  };
  FieldSizes field_sizes() const {
    const int a = text_width(texts_[int(Text::welcome_network)], *fonts_.body);
    const int b = text_width(texts_[int(Text::welcome_password)], *fonts_.body);
    const int c = text_width(content_.network, *fonts_.title), d = text_width(content_.password, *fonts_.title);
    const int label = (a > b ? a : b) + mm10(30), value = c > d ? c : d;
    return {label, value, label + value};
  }

  int code_label_width() const { return text_width(texts_[int(Text::connect_code)], *fonts_.body) + mm10(30); }
  const char *spaced_code() {
    std::snprintf(code_, sizeof(code_), "%.3s %.3s", content_.code, std::strlen(content_.code) > 3 ? content_.code + 3 : "");
    return code_;
  }

  int height(const Item &item, int width) {
    bool fits = true;
    int h = 0;
    switch (item.kind) {
    case Item::Paragraph: h = paragraph_height(width, item.text, *item.font, &fits); break;
    case Item::Rule: h = mm10(8); break;
    case Item::Fields:
      h = 2 * fonts_.title->line_height + mm10(5);
      fits = field_sizes().total <= width;
      break;
    case Item::Code:
      h = fonts_.code->ascent;
      fits = code_label_width() + text_width(spaced_code(), *fonts_.code) <= width;
      break;
    }
    fits_ &= fits;
    return h;
  }

  int items_height(int width) {
    int total = 0;
    for (int i = 0; i < count_; i++)
      total += mm10(items_[i].gap) + height(items_[i], width);
    return total;
  }

  int draw_item(const Item &item, int x, int y, int width, Align align) {
    y += mm10(item.gap);
    const auto left = [&](int used) { return align == Align::Left ? x : x + (width - used) / 2; };
    switch (item.kind) {
    case Item::Paragraph: canvas_.paragraph(x, y, width, item.text, *item.font, item.ink, align); break;
    case Item::Rule: canvas_.fill({left(mm10(140)), y, mm10(140), mm10(8)}, accent_); break;
    case Item::Fields: {
      const FieldSizes sizes = field_sizes();
      const int start = left(sizes.total);
      const Text labels[2] = {Text::welcome_network, Text::welcome_password};
      const char *const values[2] = {content_.network, content_.password};
      for (int i = 0; i < 2; i++) {
        const int baseline = y + fonts_.title->ascent + i * (fonts_.title->line_height + mm10(5));
        canvas_.text(start, baseline, texts_[int(labels[i])], *fonts_.body, kBlack);
        canvas_.text(start + sizes.label, baseline, values[i], *fonts_.title, kBlack);
      }
      break;
    }
    case Item::Code: {
      const char *code = spaced_code();
      const int start = left(code_label_width() + text_width(code, *fonts_.code)), baseline = y + fonts_.code->ascent;
      canvas_.text(start, baseline, texts_[int(Text::connect_code)], *fonts_.body, kBlack);
      canvas_.text(start + code_label_width(), baseline, code, *fonts_.code, accent_);
      break;
    }
    }
    return y + height(item, width);
  }

  // Side of the QR code or icon in the given space. Below 28 mm a QR code becomes hard to read with a phone.
  int visual_size(int width, int height) {
    const int limit = width < height ? width : height;
    const int wanted = mm10(qr_ ? 520 : 340);
    const int size = wanted < limit ? wanted : limit;
    fits_ &= size >= mm10(qr_ ? 280 : 150);
    if (!qr_)
      return size;
    const int side = Canvas::qr_side(size, qr_);
    fits_ &= side > 0;
    return side;
  }

  void draw_visual(int x, int y, int size) {
    if (qr_) {
      canvas_.qr(x, y, size, qr_);
    } else if (has_icon_) {
      canvas_.icon(icon_, x, y, size);
      if (warning_)
        canvas_.icon(Icon::Warning, x + size * 11 / 20, y + size * 11 / 20, size * 9 / 20);
    }
  }

  // Date and time on the left; problems, WiFi and battery on the right.
  struct BarLook { // tenths of a millimetre
    int edge, size, space, gap; // from the edge of the photo, of the icons, from there to the line, between the icons
  };
  static constexpr BarLook kBars[] = {{15, 55, 12, 18}, {9, 36, 8, 12}};
  int line() const { return mm10(2) > 0 ? mm10(2) : 1; }

  void status_bar(int top, BarSize bar, bool line_above = false) {
    const StatusBar &status = content_.status;
    const BarLook &look = kBars[int(bar)];
    const Font &font = bar == BarSize::Small ? *fonts_.tiny : *fonts_.small;
    const int margin = mm10(60), size = mm10(look.size), gap = mm10(look.gap);
    const int baseline = top + (size + font.ascent * 3 / 4) / 2;
    int x = canvas_.width() - margin;
    if (status.battery >= 0) {
      char percent[16];
      std::snprintf(percent, sizeof(percent), "%d%%", status.battery);
      x -= text_width(percent, font);
      canvas_.text(x, baseline, percent, font, kBlack);
      x -= size + mm10(8);
      canvas_.icon(Icon::Battery, x, top, size, status.battery);
    }
    if (status.usb) {
      x -= size * 3 / 4;
      canvas_.icon(Icon::Bolt, x, top + size / 8, size * 3 / 4);
    }
    const auto alert = [&](Icon icon, int level) {
      x -= size + gap;
      canvas_.icon(icon, x, top, size, level);
      canvas_.icon(Icon::Warning, x + size / 2, top + size / 2, size / 2);
    };
    if (status.wifi > 0) {
      x -= size + gap;
      canvas_.icon(Icon::Wifi, x, top, size, status.wifi);
    } else if (status.wifi == 0 || (status.badges & kBadgeWifi)) {
      alert(Icon::Wifi, 0);
    }
    if (status.badges & kBadgeDrive)
      alert(Icon::Cloud, -1);
    if (status.badges & kBadgeCard)
      alert(Icon::Card, -1);
    if (status.date.month > 0) {
      char text[kTextSize];
      expand(texts_[int(Text::status_updated)], text);
      if (text_width(text, font) > x - gap - margin) // many icons: only date and time remain
        expand("{date}, {time}", text);
      fits_ &= canvas_.text(margin, baseline, text, font, kBlack) <= x - gap - margin;
    }
    const int y = line_above ? top - mm10(look.space) - line() : top + size + mm10(look.space);
    canvas_.fill({margin, y, canvas_.width() - 2 * margin, line()}, kBlack);
  }

  // Title at the top, code or icon in the center with the text below, note at the bottom.
  bool portrait() {
    const int margin = mm10(70), width = canvas_.width() - 2 * margin;
    const int footer = has_footer_ ? paragraph_height(width, footer_.text, *footer_.font) : 0;
    if (has_footer_)
      canvas_.paragraph(margin, canvas_.height() - margin - footer, width, footer_.text, *footer_.font, kBlack, Align::Center);
    const int bottom = canvas_.height() - margin - footer - (has_footer_ ? mm10(40) : 0);

    const bool alone = has_icon_; // with the icon the whole group is centered
    int y = top_ + mm10(50);
    int first = 0;
    if (!alone) {
      for (; first < 2 && first < count_; first++)
        y = draw_item(items_[first], margin, y, width, Align::Center);
    }
    int rest = 0;
    for (int i = first; i < count_; i++)
      rest += mm10(items_[i].gap) + height(items_[i], width);
    const int gap = mm10(60);
    const int size = visual_size(width, bottom - y - rest - 2 * gap);
    const int free = bottom - y - size - rest - gap;
    fits_ &= free >= 0;
    y += free / 2;
    draw_visual((canvas_.width() - size) / 2, y, size);
    y += size + gap;
    for (int i = first; i < count_; i++)
      y = draw_item(items_[i], margin, y, width, Align::Center);
    return done();
  }

  // Code or icon on the left, text on the right.
  bool landscape() {
    const int margin = mm10(80), gutter = mm10(80);
    const int bottom = canvas_.height() - mm10(45), room = bottom - top_ - mm10(30);
    const int size = visual_size((canvas_.width() - 2 * margin - gutter) * 45 / 100, room);
    draw_visual(margin, bottom - (room + size) / 2, size);
    const int x = margin + size + gutter, width = canvas_.width() - x - margin;
    const int footer = has_footer_ ? mm10(60) + paragraph_height(width, footer_.text, *footer_.font) : 0;
    const int total = items_height(width) + footer;
    fits_ &= total <= room;
    int y = bottom - (room + total) / 2;
    for (int i = 0; i < count_; i++)
      y = draw_item(items_[i], x, y, width, Align::Left);
    if (has_footer_)
      canvas_.paragraph(x, y + mm10(60), width, footer_.text, *footer_.font, kBlack, Align::Left);
    return done();
  }

  bool done() const { return fits_ && !canvas_.clipped(); }

  static constexpr int kMaxItems = 8;
  const ScreenContent &content_;
  Canvas canvas_;
  const FontSet &fonts_;
  int ppi_;
  const char *const *texts_;
  uint8_t accent_;
  Date date_; // for {day}, {month}...
  Item items_[kMaxItems];
  Item footer_;
  int count_ = 0;
  int top_ = 0; // where the status bar ends
  const char *qr_ = nullptr;
  Icon icon_ = Icon::Warning;
  bool has_icon_ = false, warning_ = false, has_footer_ = false, fits_ = true;
  char code_[16] = {};
};

struct ProblemText {
  Icon icon;
  Text title, fix;
};

ProblemText problem_text(const ScreenContent &content) {
  switch (content.problem) {
  case Problem::CardMissing: return {Icon::Card, Text::problem_card_missing, Text::problem_card_missing_fix};
  case Problem::CardUnreadable: return {Icon::Card, Text::problem_card_unreadable, Text::problem_card_unreadable_fix};
  case Problem::PhotosUnreadable:
    return {Icon::Photo, Text::problem_photos_unreadable,
            content.converts ? Text::problem_photos_unreadable_fix : Text::problem_photos_unreadable_fix_prepared};
  case Problem::Network: return {Icon::Wifi, Text::problem_network, Text::problem_network_fix};
  case Problem::DriveLogin: return {Icon::Cloud, Text::problem_drive_login, Text::problem_drive_login_fix};
  case Problem::DriveUnreachable: return {Icon::Cloud, Text::problem_drive_unreachable, Text::problem_drive_unreachable_fix};
  default: return {Icon::Warning, Text::problem_internal, Text::problem_internal_fix};
  }
}

} // namespace

void wifi_qr(const char *network, const char *password, char *out, size_t size) {
  // Special characters must be preceded by a backslash.
  size_t n = 0;
  const auto put = [&](const char *s, bool escape) {
    for (; *s && n + 2 < size; s++) {
      if (escape && std::strchr("\\;,:\"", *s))
        out[n++] = '\\';
      out[n++] = *s;
    }
  };
  put("WIFI:T:WPA;S:", false);
  put(network, true);
  put(";P:", false);
  put(password, true);
  put(";;", false);
  out[n] = '\0';
}

bool draw_screen(Screen screen, const ScreenContent &content, const Panel &panel, uint8_t rotation, Frame &frame) {
  frame.fill(kWhite);
  ScreenContent shown = content;
  if (screen == Screen::ConfirmReset)
    shown.minutes = Flow::kConfirmSeconds / 60;
  if (screen == Screen::Problem) { // the bar does not repeat the problem that the screen already explains
    const Icon icon = problem_text(content).icon;
    shown.status.badges &= ~(icon == Icon::Cloud ? kBadgeDrive : (icon == Icon::Wifi ? 0 : kBadgeCard));
  }
  Layout layout(shown, panel, rotation, frame);
  if (!layout.valid())
    return false;
  const FontSet &fonts = layout.fonts();
  const bool hotspot = content.link != Link::Home;
  char network[160];
  wifi_qr(content.network, content.password, network, sizeof(network));

  switch (screen) {
  case Screen::Welcome:
    layout.title(Text::welcome_title);
    layout.qr(network);
    layout.paragraph(Text::welcome_scan, *fonts.body, 40);
    layout.item(Item::Fields, 45);
    layout.paragraph(Text::welcome_page, *fonts.small, 45);
    layout.paragraph(Text::welcome_help, *fonts.small, 0, true);
    break;

  case Screen::Connect:
  case Screen::NoPhotos: {
    const bool connect = screen == Screen::Connect;
    layout.title(connect ? Text::connect_title : Text::photos_title);
    layout.qr(hotspot ? network : content.url);
    if (hotspot) {
      layout.paragraph(content.link == Link::HotspotHomeLost ? Text::connect_lost : Text::welcome_scan, *fonts.body, 40);
      layout.item(Item::Fields, 45);
      layout.paragraph(Text::welcome_page, *fonts.small, 45);
    } else {
      layout.paragraph(layout.can_name_home() ? Text::connect_scan : Text::connect_scan_any, *fonts.body, 40);
      layout.literal(content.address, *fonts.title, 45);
      layout.item(Item::Code, 35);
    }
    if (connect)
      layout.paragraph(content.status.usb ? Text::connect_cable : (content.until_hour < 0 ? Text::connect_minutes : Text::connect_until),
                       *fonts.small, hotspot ? 25 : 45);
    else if (content.card || content.drive)
      layout.paragraph(content.drive ? Text::photos_or_drive : Text::photos_or_card, *fonts.small, hotspot ? 25 : 45);
    layout.paragraph(connect ? Text::connect_close : Text::photos_help, *fonts.small, 0, true);
    break;
  }

  case Screen::Problem: {
    const ProblemText text = problem_text(content);
    layout.alert();
    layout.icon(text.icon, text.icon != Icon::Warning);
    layout.title(text.title);
    layout.paragraph(text.fix, *fonts.body, 40);
    layout.literal(problem_code(content.problem), *fonts.small, 50);
    if (content.problem != Problem::DriveLogin) // there the remedy already says the same thing
      layout.paragraph(Text::problem_more, *fonts.small, 0, true);
    break;
  }

  case Screen::Battery:
    layout.alert();
    layout.icon(Icon::Battery, false);
    layout.title(Text::battery_title);
    layout.paragraph(Text::battery_fix, *fonts.body, 40);
    break;

  case Screen::ConfirmReset:
    layout.alert();
    layout.icon(Icon::Warning, false);
    layout.title(Text::reset_title);
    layout.paragraph(Text::reset_what, *fonts.body, 40);
    if (content.card)
      layout.paragraph(Text::reset_card, *fonts.small, 20);
    layout.paragraph(Text::reset_cancel, *fonts.title, 70);
    layout.paragraph(Text::reset_confirm, *fonts.body, 30);
    layout.paragraph(Text::reset_timeout, *fonts.small, 0, true);
    break;

  default: return false;
  }
  return layout.draw();
}

bool draw_photo_overlay(const PhotoOverlay &overlay, const Panel &panel, uint8_t rotation, Frame &frame) {
  ScreenContent content;
  content.locale = overlay.locale;
  content.status = overlay.status;
  Layout layout(content, panel, rotation, frame);
  if (!layout.valid())
    return false;
  const Size view = panel.viewer(rotation);
  const bool at_top = overlay.place >= LabelPlace::TopLeft;
  const bool day = overlay.bar == Bar::Day && overlay.status.date.month > 0, status = overlay.bar == Bar::Status; // no day, no bar
  const bool room = overlay.bar == Bar::Day && !overlay.prepared; // what is not of the photo stays white even without the day
  const int bar = day || room ? day_bar_height(panel) : (status ? layout.photo_bar_height(overlay.bar_size) : 0);
  const int bottom = view.h - (overlay.bar_at_bottom ? bar : 0);
  const Rect whole = room ? room_beside_day_bar(panel, rotation, overlay.bar_at_bottom) : Rect{0, 0, view.w, view.h};
  const bool ok = day ? layout.day_bar(overlay.weather, bar, overlay.bar_at_bottom) : !status || layout.photo_bar(overlay.bar_size, overlay.bar_at_bottom);
  const int icons = status ? 0 : draw_badges(overlay.status.badges, panel, rotation, frame, overlay.bar_at_bottom ? bar : 0);
  for (int i = 0; i < (overlay.pair ? 2 : 1); i++) {
    Rect area = overlay.pair ? pair_slot(whole, i, pair_gap(panel)) : whole;
    if (at_top && area.y == 0 && !overlay.bar_at_bottom)
      area.y += bar, area.h -= bar;
    if (!at_top && area.y + area.h == view.h && overlay.bar_at_bottom)
      area.h -= bar;
    if (!at_top && area.x + area.w == view.w && area.y + area.h == bottom)
      area.w -= icons;
    layout.photo_caption(i ? overlay.labels.second : overlay.labels.first, area, overlay.place);
  }
  return ok;
}

int draw_badges(uint8_t badges, const Panel &panel, uint8_t rotation, Frame &frame, int above) {
  constexpr int kCount = 4;
  const Icon icons[kCount] = {Icon::Battery, Icon::Wifi, Icon::Cloud, Icon::Card};
  int count = 0;
  for (int i = 0; i < kCount; i++)
    count += (badges >> i) & 1;
  if (count == 0)
    return 0;
  Canvas canvas(frame, rotation);
  const auto mm10 = [&](int tenths) { return (tenths * panel.ppi + 127) / 254; };
  const int size = mm10(70), pad = mm10(12), margin = mm10(30);
  const int w = count * size + 2 * pad, h = size + 2 * pad;
  int x = canvas.width() - margin - w;
  const int y = canvas.height() - above - margin - h;
  canvas.round_rect({x, y, w, h}, mm10(20), kWhite);
  x += pad;
  for (int i = 0; i < kCount; i++) {
    if (!((badges >> i) & 1))
      continue;
    canvas.icon(icons[i], x, y + pad, size);
    if (icons[i] != Icon::Battery) // the photo source cannot be reached
      canvas.icon(Icon::Warning, x + size / 2, y + pad + size / 2, size / 2);
    x += size;
  }
  return w + margin;
}

} // namespace pf
