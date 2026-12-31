// Le schermate della cornice, disegnate con lo stesso codice sulla board e nel simulatore.
#pragma once
#include "photoframe/canvas.h"
#include "photoframe/flow.h"

namespace pf {

struct Date {
  int year = 0, month = 0, day = 0, weekday = 0; // month 1-12, 0 = sconosciuta; weekday 0 = domenica
};

// La barra in alto. Vale per il momento in cui la schermata viene disegnata.
struct StatusBar {
  Date date; // month 0 = orologio non ancora impostato
  int hour = 0, minute = 0;
  int wifi = -1;    // tacche da 1 a 3; 0 = WiFi di casa irraggiungibile; -1 = non configurato o spento
  int battery = -1; // percentuale; -1 = sconosciuta
  bool usb = false;
  uint8_t badges = 0; // altri problemi in corso, combinazione di Badge
};

struct ScreenContent {
  StatusBar status;
  const char *locale = nullptr;    // nullptr = l'unica lingua del firmware
  const char *button = "NEXT";     // nome stampato sul pulsante
  Link link = Link::Home;          // per Connect e NoPhotos
  const char *network = "";        // rete creata dalla cornice
  const char *password = "";
  const char *url = "";            // indirizzo con il codice, finisce nel QR
  const char *address = "";        // indirizzo da leggere: photoframe.local, oppure 192.168.4.1 sulla rete della cornice
  const char *home_network = "";   // WiFi di casa a cui è collegata
  const char *code = "";           // sei cifre
  int until_hour = -1, until_minute = 0; // ora di chiusura; -1 = orologio non ancora impostato
  int minutes = Flow::kIdleSeconds / 60;
  bool card = true;                // la cornice ha il lettore SD
  Problem problem = Problem::Internal;
};

// Disegna una schermata (non Photo) su un frame già creato. Restituisce false se qualcosa non ci sta.
bool draw_screen(Screen screen, const ScreenContent &content, const Panel &panel, uint8_t rotation, Frame &frame);

// Icone nell'angolo in basso a destra della foto. badges = combinazione di Badge. Restituisce la larghezza occupata.
int draw_badges(uint8_t badges, const Panel &panel, uint8_t rotation, Frame &frame);

// Testi sopra la foto. Sono impostazioni: di partenza c'è solo draw_badges().
struct PhotoOverlay {
  const char *locale = nullptr;
  bool bar = false; // barra di stato; contiene già le icone dei problemi
  StatusBar status;
  const char *name = ""; // nome della foto, vuoto = niente
  Date taken;            // data dello scatto, year 0 = niente
};
bool draw_photo_overlay(const PhotoOverlay &overlay, const Panel &panel, uint8_t rotation, Frame &frame);

// Contenuto del QR per collegarsi a una rete WiFi.
void wifi_qr(const char *network, const char *password, char *out, size_t size);

} // namespace pf
