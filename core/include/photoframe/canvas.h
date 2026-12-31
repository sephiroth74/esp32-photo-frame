// Disegno su un Frame in coordinate di chi guarda, qualunque sia la rotazione.
#pragma once
#include "photoframe/font.h"
#include "photoframe/frame.h"

namespace pf {

enum class Align : uint8_t { Left, Center, Right };

enum class Icon : uint8_t { Warning, Battery, Card, Photo, Wifi, Cloud, Bolt };

class Canvas {
public:
  Canvas(Frame &frame, uint8_t rotation)
      : frame_(frame), native_{frame.width(), frame.height()}, rotation_(rotation & 3),
        size_(rotation & 1 ? Size{frame.height(), frame.width()} : native_) {}

  int width() const { return size_.w; }
  int height() const { return size_.h; }
  // Diventa true se qualcosa è finito fuori dallo schermo.
  bool clipped() const { return clipped_; }
  bool has_color() const { return frame_.format() == PixelFormat::Color4; }

  void pixel(int x, int y, uint8_t ink) {
    if (x < 0 || y < 0 || x >= size_.w || y >= size_.h) {
      clipped_ = true;
      return;
    }
    const Point p = to_native({x, y}, native_, rotation_);
    frame_.set(p.x, p.y, ink);
  }
  void fill(Rect r, uint8_t ink);
  void round_rect(Rect r, int radius, uint8_t ink);
  // level: per Wifi tacche da 0 a 3, per Battery percentuale di carica; -1 = aspetto fisso.
  void icon(Icon icon, int x, int y, int size, int level = -1);

  // Una riga di testo UTF-8. y è la linea di base. Restituisce la larghezza.
  int text(int x, int y, const char *utf8, const Font &font, uint8_t ink, int length = -1);

  // Testo a capo per parole in righe di lunghezza simile, dentro una colonna. Restituisce l'altezza usata.
  int paragraph(int x, int y, int width, const char *utf8, const Font &font, uint8_t ink, Align align);

  // Codice QR nel quadrato di lato massimo size. Restituisce il lato effettivo, 0 se il testo non ci sta.
  int qr(int x, int y, int size, const char *text);
  static int qr_side(int size, const char *text);

private:
  Frame &frame_;
  Size native_;
  uint8_t rotation_;
  Size size_;
  bool clipped_ = false;
};

// Decodifica un carattere UTF-8 e avanza il puntatore.
uint32_t next_codepoint(const char *&utf8);
int text_width(const char *utf8, const Font &font, int length = -1);
// fits diventa false se una parola è più larga della colonna.
int paragraph_height(int width, const char *utf8, const Font &font, bool *fits = nullptr);

} // namespace pf
