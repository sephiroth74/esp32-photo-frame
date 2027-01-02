#include "photoframe/canvas.h"
#include "qrcodegen/qrcodegen.h"
#include <cmath>
#include <cstring>

namespace pf {

const Glyph &Font::glyph(uint32_t codepoint, bool *found) const {
  if (codepoint == 0xA0) // non-breaking space
    codepoint = ' ';
  int lo = 0, hi = count - 1, fallback = 0;
  while (lo <= hi) {
    const int mid = (lo + hi) / 2;
    if (glyphs[mid].codepoint == codepoint) {
      if (found)
        *found = true;
      return glyphs[mid];
    }
    glyphs[mid].codepoint < codepoint ? lo = mid + 1 : hi = mid - 1;
  }
  if (found)
    *found = false;
  for (int i = 0; i < count; i++)
    if (glyphs[i].codepoint == '?')
      fallback = i;
  return glyphs[fallback];
}

uint32_t next_codepoint(const char *&s) {
  const auto byte = [&](int i) { return uint8_t(s[i]); };
  const uint8_t c = byte(0);
  if (c < 0x80) {
    s += 1;
    return c;
  }
  const int extra = c >= 0xF0 ? 3 : (c >= 0xE0 ? 2 : 1);
  uint32_t value = c & (0x3F >> extra);
  for (int i = 1; i <= extra; i++) {
    if ((byte(i) & 0xC0) != 0x80) { // interrupted sequence
      s += i;
      return '?';
    }
    value = (value << 6) | (byte(i) & 0x3F);
  }
  s += extra + 1;
  return value;
}

int text_width(const char *utf8, const Font &font, int length) {
  const char *end = utf8 + (length < 0 ? std::strlen(utf8) : length);
  int width = 0;
  while (utf8 < end)
    width += font.glyph(next_codepoint(utf8)).advance;
  return width;
}

// Next line that fits in width: returns its length and moves text past the space.
static int next_line(const char *&text, const Font &font, int width, bool *fits) {
  const char *start = text;
  int best = 0;
  for (const char *p = start;; p++) {
    if (*p != ' ' && *p != '\0')
      continue;
    const int length = p - start;
    if (text_width(start, font, length) > width) {
      if (best == 0) { // word too long: the line is drawn anyway, but it must be reported
        best = length;
        if (fits)
          *fits = false;
      }
      break;
    }
    best = length;
    if (*p == '\0')
      break;
  }
  text = start + best;
  while (*text == ' ')
    text++;
  return best;
}

static int count_lines(const char *text, const Font &font, int width, bool *fits) {
  int lines = 0;
  while (*text) {
    next_line(text, font, width, fits);
    lines++;
  }
  return lines;
}

int paragraph_height(int width, const char *utf8, const Font &font, bool *fits) {
  if (fits)
    *fits = true;
  return count_lines(utf8, font, width, fits) * font.line_height;
}

void Canvas::fill(Rect r, uint8_t ink) {
  for (int y = r.y; y < r.y + r.h; y++)
    for (int x = r.x; x < r.x + r.w; x++)
      pixel(x, y, ink);
}

int Canvas::text(int x, int y, const char *utf8, const Font &font, uint8_t ink, int length) {
  const char *end = utf8 + (length < 0 ? std::strlen(utf8) : length);
  const int start = x;
  while (utf8 < end) {
    const Glyph &g = font.glyph(next_codepoint(utf8));
    const uint8_t *bits = font.bits + g.offset;
    const int stride = (g.width + 7) / 8;
    for (int gy = 0; gy < g.height; gy++, bits += stride)
      for (int gx = 0; gx < g.width; gx++)
        if (bits[gx >> 3] & (0x80 >> (gx & 7)))
          pixel(x + g.left + gx, y + g.top + gy, ink);
    x += g.advance;
  }
  return x - start;
}

int Canvas::paragraph(int x, int y, int width, const char *utf8, const Font &font, uint8_t ink, Align align) {
  // Narrowest column that adds no lines: avoids a last line with a single word.
  const int lines = count_lines(utf8, font, width, nullptr);
  int narrow = width / 3, wide = width;
  while (narrow < wide) {
    const int mid = (narrow + wide) / 2;
    bool fits = true;
    if (count_lines(utf8, font, mid, &fits) <= lines && fits)
      wide = mid;
    else
      narrow = mid + 1;
  }
  int baseline = y + font.ascent;
  while (*utf8) {
    const char *line = utf8;
    const int length = next_line(utf8, font, wide, nullptr);
    const int free = width - text_width(line, font, length);
    text(x + (align == Align::Left ? 0 : (align == Align::Center ? free / 2 : free)), baseline, line, font, ink, length);
    baseline += font.line_height;
  }
  return lines * font.line_height;
}

static constexpr int kQrMaxVersion = 10; // 271 bytes: enough for a WiFi network with a long password

static bool encode_qr(const char *text, uint8_t *code) {
  uint8_t temp[qrcodegen_BUFFER_LEN_FOR_VERSION(kQrMaxVersion)];
  return qrcodegen_encodeText(text, temp, code, qrcodegen_Ecc_MEDIUM, 1, kQrMaxVersion, qrcodegen_Mask_AUTO, true);
}

int Canvas::qr_side(int size, const char *text) {
  uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(kQrMaxVersion)];
  if (!encode_qr(text, code))
    return 0;
  const int modules = qrcodegen_getSize(code);
  return size / modules * modules;
}

int Canvas::qr(int x, int y, int size, const char *text) {
  uint8_t code[qrcodegen_BUFFER_LEN_FOR_VERSION(kQrMaxVersion)];
  if (!encode_qr(text, code))
    return 0;
  const int modules = qrcodegen_getSize(code), module = size / modules;
  for (int my = 0; my < modules; my++)
    for (int mx = 0; mx < modules; mx++)
      fill({x + mx * module, y + my * module, module, module}, qrcodegen_getModule(code, mx, my) ? kBlack : kWhite);
  return module * modules;
}

// --- Shapes: signed distance from the edge, negative inside. This way icons adapt to any size. ---

static float box(float x, float y, float cx, float cy, float hw, float hh, float r) {
  const float dx = std::fabs(x - cx) - hw + r, dy = std::fabs(y - cy) - hh + r;
  const float ox = std::fmax(dx, 0.0f), oy = std::fmax(dy, 0.0f);
  return std::sqrt(ox * ox + oy * oy) + std::fmin(std::fmax(dx, dy), 0.0f) - r;
}
static float disc(float x, float y, float cx, float cy, float r) {
  return std::sqrt((x - cx) * (x - cx) + (y - cy) * (y - cy)) - r;
}
static float segment(float x, float y, float ax, float ay, float bx, float by, float r) {
  const float px = x - ax, py = y - ay, dx = bx - ax, dy = by - ay;
  float t = (px * dx + py * dy) / (dx * dx + dy * dy);
  t = t < 0 ? 0 : (t > 1 ? 1 : t);
  return std::sqrt((px - dx * t) * (px - dx * t) + (py - dy * t) * (py - dy * t)) - r;
}
static bool outline(float d, float thickness) { return d <= 0 && d > -thickness; }

static constexpr int kClear = -1;

static float cloud(float x, float y) {
  return std::fmin(std::fmin(disc(x, y, 0.30f, 0.56f, 0.18f), disc(x, y, 0.52f, 0.42f, 0.24f)),
                   std::fmin(disc(x, y, 0.75f, 0.57f, 0.17f), box(x, y, 0.52f, 0.60f, 0.38f, 0.14f, 0.13f)));
}

// Yellow with a black edge: yellow alone cannot be seen on white.
static int sun(float x, float y, float cx, float cy, float size) {
  constexpr float t = 0.032f;
  float shape = disc(x, y, cx, cy, 0.20f * size);
  for (int i = 0; i < 8; i++) {
    static const float ax[] = {1, 0.7071f, 0, -0.7071f, -1, -0.7071f, 0, 0.7071f};
    const float dx = ax[i] * size, dy = ax[(i + 6) % 8] * size;
    shape = std::fmin(shape, segment(x, y, cx + 0.34f * dx, cy + 0.34f * dy, cx + 0.43f * dx, cy + 0.43f * dy, 0.055f * size));
  }
  return shape > 0 ? kClear : (shape > -t ? int(kBlack) : int(kYellow));
}

static bool inside_bolt(float x, float y) {
  static const float px[] = {0.60f, 0.20f, 0.46f, 0.38f, 0.80f, 0.54f}, py[] = {0.05f, 0.56f, 0.56f, 0.95f, 0.40f, 0.40f};
  bool inside = false;
  for (int i = 0, j = 5; i < 6; j = i++)
    if ((py[i] > y) != (py[j] > y) && x < (px[j] - px[i]) * (y - py[i]) / (py[j] - py[i]) + px[i])
      inside = !inside;
  return inside;
}

// Ink of an icon at point (x, y), with coordinates 0..1; kClear where the background shows.
static int icon_ink(Icon icon, float x, float y, int level) {
  constexpr float t = 0.06f;
  switch (icon) {
  case Icon::Warning: {
    // Triangle with rounded corners.
    const float side = std::fmax(0.866f * std::fabs(x - 0.5f) * 2.0f * 0.98f - (y - 0.16f) * 0.98f, (y - 0.84f) * 1.0f);
    if (side > 0) // a thin white outline, to separate it from what is underneath
      return side < 0.07f ? int(kWhite) : kClear;
    if (segment(x, y, 0.5f, 0.42f, 0.5f, 0.60f, 0.045f) <= 0 || disc(x, y, 0.5f, 0.73f, 0.05f) <= 0)
      return kWhite;
    return kRed;
  }
  case Icon::Battery:
    if (outline(box(x, y, 0.46f, 0.5f, 0.40f, 0.23f, 0.07f), t) || box(x, y, 0.91f, 0.5f, 0.04f, 0.09f, 0.02f) <= 0)
      return kBlack;
    if (std::fabs(y - 0.5f) <= 0.12f && x >= 0.16f && x <= (level < 0 ? 0.28f : 0.16f + 0.0060f * (level > 5 ? level : 5)))
      return level > 20 ? kBlack : kRed;
    return box(x, y, 0.46f, 0.5f, 0.40f, 0.23f, 0.07f) <= 0 ? int(kWhite) : kClear;
  case Icon::Card: {
    const float shape = std::fmax(box(x, y, 0.5f, 0.5f, 0.31f, 0.42f, 0.05f), (x - y - 0.52f) * 0.707f);
    if (shape > 0)
      return kClear;
    if (outline(shape, t))
      return kBlack;
    for (int i = 0; i < 4; i++)
      if (box(x, y, 0.32f + i * 0.10f, 0.27f, 0.025f, 0.07f, 0.01f) <= 0)
        return kBlack;
    return kWhite;
  }
  case Icon::Photo: {
    const float shape = box(x, y, 0.5f, 0.5f, 0.45f, 0.36f, 0.06f);
    if (shape > 0)
      return kClear;
    if (outline(shape, t))
      return kBlack;
    if (disc(x, y, 0.30f, 0.36f, 0.07f) <= 0)
      return kYellow;
    if (y < 0.76f && (y - 0.40f > std::fabs(x - 0.62f) * 1.1f || y - 0.55f > std::fabs(x - 0.32f) * 1.1f))
      return kBlack;
    return kWhite;
  }
  case Icon::Wifi: {
    if (disc(x, y, 0.5f, 0.80f, 0.07f) <= 0)
      return kBlack;
    const float r = disc(x, y, 0.5f, 0.80f, 0.0f);
    if (0.80f - y > std::fabs(x - 0.5f) * 0.95f)
      for (int i = 0; i < 3; i++)
        if (std::fabs(r - 0.24f - i * 0.18f) <= (level < 0 || i < level ? 0.045f : 0.018f)) // bar that is off: thin line
          return kBlack;
    return kClear;
  }
  case Icon::Bolt: return inside_bolt(x, y) ? int(kBlack) : kClear;
  case Icon::Cloud: {
    const float shape = cloud(x, y);
    if (shape > 0)
      return kClear;
    return outline(shape, t) ? kBlack : kWhite;
  }
  case Icon::Sun: return sun(x, y, 0.5f, 0.5f, 1.1f);
  case Icon::SunCloud: {
    const float shape = cloud((x - 0.02f) / 0.84f, (y - 0.22f) / 0.84f) * 0.84f;
    if (shape > 0)
      return sun(x, y, 0.66f, 0.34f, 0.78f);
    return outline(shape, 0.05f) ? kBlack : kWhite;
  }
  case Icon::Clouds: {
    const float front = cloud((x - 0.0f) / 0.86f, (y - 0.20f) / 0.86f) * 0.86f;
    const float back = cloud((x - 0.36f) / 0.62f, (y - 0.06f) / 0.62f) * 0.62f;
    if (front <= 0)
      return outline(front, 0.05f) ? kBlack : kWhite;
    return back > 0 || front < 0.035f ? kClear : (outline(back, 0.05f) ? kBlack : kWhite);
  }
  case Icon::Fog:
  case Icon::Rain:
  case Icon::Snow:
  case Icon::Storm: {
    const float above = cloud(x, y + 0.16f);
    if (icon == Icon::Storm) { // the lightning is in front of the cloud
      const float bx = (x - 0.28f) / 0.46f, by = (y - 0.46f) / 0.54f;
      constexpr float e = 0.075f;
      if (inside_bolt(bx, by))
        return inside_bolt(bx - e, by) && inside_bolt(bx + e, by) && inside_bolt(bx, by - e) && inside_bolt(bx, by + e) ? kYellow : kBlack;
    }
    if (above <= 0)
      return outline(above, 0.05f) ? kBlack : kWhite;
    for (int i = 0; i < 3; i++) {
      const float cx = 0.30f + 0.22f * i;
      if (icon == Icon::Rain && segment(x, y, cx + 0.03f, 0.72f, cx - 0.04f, 0.90f, 0.032f) <= 0)
        return kBlue;
      if (icon == Icon::Snow && disc(x, y, cx, i == 1 ? 0.90f : 0.76f, 0.055f) <= 0)
        return kBlue;
      if (icon == Icon::Fog && i < 2 && segment(x, y, 0.20f + 0.1f * i, 0.76f + 0.13f * i, 0.72f + 0.1f * i, 0.76f + 0.13f * i, 0.025f) <= 0)
        return kBlack;
    }
    return kClear;
  }
  }
  return kClear;
}

void Canvas::round_rect(Rect r, int radius, uint8_t ink) {
  for (int y = 0; y < r.h; y++)
    for (int x = 0; x < r.w; x++)
      if (box(x + 0.5f, y + 0.5f, r.w / 2.0f, r.h / 2.0f, r.w / 2.0f, r.h / 2.0f, radius) <= 0)
        pixel(r.x + x, r.y + y, ink);
}

void Canvas::icon(Icon icon, int x, int y, int size, int level) {
  for (int py = 0; py < size; py++)
    for (int px = 0; px < size; px++) {
      const int ink = icon_ink(icon, (px + 0.5f) / size, (py + 0.5f) / size, level);
      if (ink != kClear) // in black and white the frame turns colors into white: here they must be dark
        pixel(x + px, y + py, has_color() || ink == kWhite || ink == kYellow ? ink : kBlack);
    }
}

} // namespace pf
