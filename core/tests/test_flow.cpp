// Comportamento della cornice. Ogni riga delle tabelle di docs/DEVICE_UX.md ha qui il suo controllo.
#include "photoframe/flow.h"
#include "test_util.h"

using namespace pf;
using C = Command;
using S = Screen;

static const char *const kNames[] = {"Prossima", "Stessa",   "Benvenuto",  "Collegati", "NessunaFoto", "Problema",   "Batteria", "Conferma",
                                     "WiFiCasa", "ReteMia",  "SpegniRete", "Ok",        "Errore",      "Elimina",    "Dormi"};

// Al posto della scheda: esegue i comandi e tiene il conto.
struct Frame_ {
  Flow flow;
  uint32_t now = 1000;
  std::string log;
  // Come rispondono foto e rete.
  Problem photo = Problem::None;
  bool copy = false; // la foto corrente si può ridisegnare anche senza la sorgente
  bool no_photos = false, source_down = false, home = true, same_address = true, panel_ok = true;
  int refreshes = 0;

  explicit Frame_(const FlowState &state = {}, const FlowConfig &config = {}) : flow(state, config) {}

  // Esegue i comandi in coda finché ce ne sono. hold = fermati a refresh iniziato.
  std::string run(bool hold = false) {
    log.clear();
    C c;
    while (flow.next(c)) {
      log += (log.empty() ? "" : " ") + std::string(kNames[int(c)]);
      switch (c) {
      case C::ShowNextPhoto:
      case C::ShowSamePhoto:
        if (hold)
          return log;
        if (source_down && c == C::ShowNextPhoto) {
          flow.source_unreachable(photo, now += 5);
          break;
        }
        if ((photo != Problem::None && !(copy && c == C::ShowSamePhoto)) || no_photos) {
          flow.photo_failed(photo, now += 5);
          break;
        }
        done();
        break;
      case C::DrawWelcome:
      case C::DrawConnect:
      case C::DrawNoPhotos:
      case C::DrawProblem:
      case C::DrawBattery:
      case C::DrawConfirmReset:
        if (hold)
          return log;
        done();
        break;
      case C::JoinHome:
        if (hold)
          return log;
        home ? flow.home_joined(now += 3, same_address) : flow.home_failed(now += 20);
        break;
      default: break;
      }
    }
    return log;
  }
  void done() {
    refreshes++;
    panel_ok ? flow.drawn(now += 27) : flow.display_failed(now += 60);
  }
  std::string gesture(Gesture g) {
    flow.gesture(g, now);
    return run();
  }
  // Sveglia da pulsante e gesto.
  std::string wake(Gesture g, BatteryLevel level = BatteryLevel::Ok, bool usb = false) {
    flow.boot(Boot::Button, level, usb, now);
    const std::string before = run();
    const std::string after = gesture(g);
    return before.empty() ? after : before + " | " + after;
  }
  std::string boot(Boot cause, BatteryLevel level = BatteryLevel::Ok, bool usb = false) {
    flow.boot(cause, level, usb, now);
    return run();
  }
  std::string wait(uint32_t seconds) {
    flow.tick(now += seconds);
    return run();
  }
  S shown() const { return flow.state().shown; }
};

static FlowState at(S shown, bool home_wifi = true) {
  FlowState s;
  s.shown = shown;
  s.configured = shown != S::Welcome;
  s.home_wifi = home_wifi && s.configured;
  if (shown == S::Problem)
    s.problem = Problem::CardMissing;
  if (shown == S::Welcome || !home_wifi)
    s.shown_link = Link::Hotspot;
  return s;
}

static void expect(const std::string &got, const std::string &wanted, int line) {
  g_checks++;
  if (got != wanted) {
    g_failures++;
    std::printf("  FALLITO riga %d\n    atteso:   %s\n    ottenuto: %s\n", line, wanted.c_str(), got.c_str());
  }
}
#define EXPECT(got, wanted) expect(got, wanted, __LINE__)

static Gesture hold_for(uint32_t ms) {
  Button b;
  b.press(5000);
  const Gesture early = b.poll(5000 + ms);
  const Gesture late = b.release(5000 + ms);
  return early != Gesture::None ? early : late;
}

static void test_button() {
  CHECK(hold_for(10) == Gesture::None); // rimbalzo
  CHECK(hold_for(100) == Gesture::Short);
  CHECK(hold_for(2999) == Gesture::Short);
  CHECK(hold_for(3000) == Gesture::Long);
  CHECK(hold_for(9999) == Gesture::Long);
  CHECK(hold_for(10000) == Gesture::None);
  CHECK(hold_for(19999) == Gesture::None);
  CHECK(hold_for(20000) == Gesture::Reset);

  Button b;
  CHECK(b.led(0) == Led::Off);
  b.press(0);
  CHECK(b.led(0) == Led::White && b.led(149) == Led::White && b.led(150) == Led::Off);
  CHECK(b.led(2999) == Led::Off && b.led(3000) == Led::Blue && b.led(9999) == Led::Blue);
  CHECK(b.led(10000) == Led::RedBlink && b.led(19999) == Led::RedBlink && b.led(20000) == Led::Red);
  CHECK(b.poll(20000) == Gesture::Reset);
  CHECK(b.poll(20001) == Gesture::None && b.release(21000) == Gesture::None); // una volta sola
  b.press(0xFFFFFF00u); // il contatore dei millisecondi riparte da zero ogni 49 giorni
  CHECK(b.release(3000) == Gesture::Long);
}

static void test_schedule() {
  FlowConfig c; // ogni 4 ore, notte 23-7
  CHECK(seconds_to_next_photo(c, 8 * 60) == 4 * 3600);
  CHECK(seconds_to_next_photo(c, 18 * 60 + 59) == 4 * 3600);
  CHECK(seconds_to_next_photo(c, 19 * 60) == 12 * 3600); // cadrebbe alle 23: si passa alle 7
  CHECK(seconds_to_next_photo(c, 22 * 60) == 9 * 3600);
  CHECK(seconds_to_next_photo(c, 3 * 60) == 4 * 3600); // alle 7 in punto si può
  CHECK(seconds_to_next_photo(c, 2 * 60) == 5 * 3600);
  CHECK(seconds_to_next_photo(c, -1) == 4 * 3600);
  c.night_start = 60, c.night_end = 6 * 60;
  CHECK(seconds_to_next_photo(c, 22 * 60) == 8 * 3600);
  c.night = false;
  CHECK(seconds_to_next_photo(c, 22 * 60) == 4 * 3600);
  for (int m = 0; m < 1440; m++) {
    FlowConfig d;
    const uint32_t landing = (m + seconds_to_next_photo(d, m) / 60) % 1440;
    CHECK(landing >= 7 * 60 && landing < 23 * 60);
  }
}

static void test_first_start() {
  Frame_ f;
  EXPECT(f.boot(Boot::PowerOn), "ReteMia Benvenuto");
  EXPECT(f.wait(599), "");
  EXPECT(f.wait(1), "SpegniRete Dormi");
  CHECK(f.flow.sleep_seconds() == 0 && f.shown() == S::Welcome);
  // Breve e lungo riaccendono la rete senza ridisegnare.
  EXPECT(f.wake(Gesture::Short), "ReteMia Ok");
  EXPECT(f.wait(600), "SpegniRete Dormi");
  EXPECT(f.wake(Gesture::Long), "ReteMia Ok");
  // Configurazione con il WiFi di casa, poi foto.
  f.flow.setup_done(true, f.now);
  EXPECT(f.run(), "Collegati");
  CHECK(f.flow.link() == Link::Home);
  f.flow.photos_added(f.now);
  EXPECT(f.run(), "");
  f.flow.close_requested(f.now);
  EXPECT(f.run(), "SpegniRete Prossima Dormi");
  CHECK(f.shown() == S::Photo);

  Frame_ g; // senza WiFi di casa e senza foto
  g.boot(Boot::PowerOn);
  g.no_photos = true;
  g.flow.setup_done(false, g.now);
  EXPECT(g.run(), "Stessa NessunaFoto");
  CHECK(g.flow.link() == Link::Hotspot);

  Frame_ h; // configurazione completata mentre il display sta ancora disegnando
  h.flow.boot(Boot::PowerOn, BatteryLevel::Ok, false, h.now);
  EXPECT(h.run(true), "ReteMia Benvenuto");
  h.flow.setup_done(true, h.now);
  EXPECT(h.run(), "");
  h.flow.drawn(h.now += 27);
  EXPECT(h.run(), "Collegati");
}

static void test_photo() {
  Frame_ f(at(S::Photo));
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi");
  CHECK(f.flow.sleep_seconds() == 4 * 3600);
  EXPECT(f.wake(Gesture::Short), "Prossima Dormi");
  EXPECT(f.wake(Gesture::None), "Dormi"); // pressione annullata
  EXPECT(f.boot(Boot::PowerOn), "Stessa Dormi"); // RST
  EXPECT(f.wake(Gesture::Long), "WiFiCasa Collegati");
  EXPECT(f.gesture(Gesture::Short), "SpegniRete Stessa Dormi");
  f.wake(Gesture::Long);
  EXPECT(f.gesture(Gesture::Long), "SpegniRete Stessa Dormi");
  f.wake(Gesture::Long);
  EXPECT(f.wait(599), "");
  f.flow.activity(f.now); // qualcuno usa la pagina: il conto riparte
  EXPECT(f.wait(599), "");
  EXPECT(f.wait(1), "SpegniRete Stessa Dormi");
  // Finché il pulsante è premuto non ci si riaddormenta.
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  EXPECT(f.wait(15), "");
  EXPECT(f.gesture(Gesture::Short), "Prossima Dormi");

  Frame_ g(at(S::Photo, false)); // senza WiFi di casa
  EXPECT(g.wake(Gesture::Long), "ReteMia Collegati");
  CHECK(g.flow.link() == Link::Hotspot);
}

static void test_connect() {
  Frame_ f(at(S::Photo));
  f.home = false;
  EXPECT(f.wake(Gesture::Long), "WiFiCasa ReteMia Collegati");
  CHECK(f.flow.link() == Link::HotspotHomeLost);
  EXPECT(f.gesture(Gesture::Short), "SpegniRete Stessa Dormi");

  f.home = true;
  f.wake(Gesture::Long);
  f.flow.network_lost(f.now); // cade per un momento: stesso indirizzo, niente refresh
  EXPECT(f.run(), "WiFiCasa Ok");
  f.same_address = false;
  f.flow.network_lost(f.now);
  EXPECT(f.run(), "WiFiCasa Collegati");
  f.home = false;
  f.flow.network_lost(f.now);
  EXPECT(f.run(), "WiFiCasa ReteMia Collegati");
  f.flow.setup_done(true, f.now); // nuova password impostata dal telefono
  EXPECT(f.run(), "Collegati");
  CHECK(f.flow.link() == Link::Home);
  f.flow.photo_chosen(f.now); // "Mostra ora": la rete resta attiva
  EXPECT(f.run(), "Stessa");
  EXPECT(f.wait(600), "SpegniRete Dormi");
}

static void test_no_photos() {
  Frame_ f(at(S::Photo));
  f.no_photos = true;
  EXPECT(f.boot(Boot::Timer), "Prossima WiFiCasa NessunaFoto");
  EXPECT(f.wait(600), "SpegniRete Dormi");
  CHECK(f.flow.sleep_seconds() == 4 * 3600);
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi"); // ricontrolla da sola, senza refresh
  EXPECT(f.wake(Gesture::Short), "Prossima WiFiCasa Ok");
  EXPECT(f.wait(600), "SpegniRete Dormi");
  EXPECT(f.wake(Gesture::Long), "Prossima WiFiCasa Ok");
  f.flow.upload(true, f.now);
  f.no_photos = false;
  f.flow.photos_added(f.now);
  EXPECT(f.run(), ""); // si disegna a upload finito
  EXPECT(f.wait(2000), "");
  f.flow.upload(false, f.now);
  EXPECT(f.run(), "Prossima");
  EXPECT(f.wait(600), "SpegniRete Dormi");

  Frame_ g(at(S::NoPhotos)); // il router ha dato un altro indirizzo: il codice va ridisegnato
  g.no_photos = true;
  g.same_address = false;
  EXPECT(g.wake(Gesture::Short), "Prossima WiFiCasa NessunaFoto");
  Frame_ h(at(S::NoPhotos));
  h.no_photos = true;
  h.home = false;
  EXPECT(h.wake(Gesture::Short), "Prossima WiFiCasa ReteMia NessunaFoto");
  CHECK(h.flow.state().shown_link == Link::HotspotHomeLost);
}

static void test_problem() {
  Frame_ f(at(S::Photo));
  f.photo = Problem::CardMissing;
  EXPECT(f.wake(Gesture::Short), "Prossima Problema Dormi"); // chi preme vuole una spiegazione
  CHECK(f.flow.sleep_seconds() == 3600 && f.flow.state().problem == Problem::CardMissing);
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi"); // stesso problema: niente refresh
  EXPECT(f.wake(Gesture::Short), "Prossima Errore Dormi"); // ma a chi preme si risponde con il LED
  f.photo = Problem::PhotosUnreadable;
  EXPECT(f.wake(Gesture::Short), "Prossima Problema Dormi");
  EXPECT(f.wake(Gesture::Long), "WiFiCasa Collegati");
  f.photo = Problem::None;
  EXPECT(f.gesture(Gesture::Short), "SpegniRete Stessa Dormi");
  CHECK(f.flow.state().problem == Problem::None);

  const char *const codes[] = {"", "SD-01", "SD-02", "IMG-01", "NET-01", "DRV-01", "DRV-02", "SYS-01"};
  for (int i = 0; i <= int(Problem::Internal); i++)
    CHECK(std::string(problem_code(Problem(i))) == codes[i]);
}

static void test_source_unreachable() {
  Frame_ f(at(S::Photo));
  f.source_down = true;
  f.photo = Problem::Network;
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi");
  EXPECT(f.wake(Gesture::Short), "Prossima Errore Dormi");
  CHECK(f.flow.badges() == 0);
  f.photo = Problem::None; // la stessa foto si può ridisegnare
  f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
  Command c;
  CHECK(f.flow.next(c) && c == C::ShowNextPhoto);
  f.flow.source_unreachable(Problem::Network, f.now);
  EXPECT(f.run(), "Stessa Dormi"); // terzo tentativo: compare l'icona
  CHECK(f.flow.badges() == kBadgeWifi);
  f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
  CHECK(f.flow.next(c));
  f.flow.source_unreachable(Problem::Network, f.now);
  EXPECT(f.run(), "Dormi"); // l'icona c'è già
  f.flow.source_ok();
  CHECK(f.flow.badges() == 0);

  Frame_ g(at(S::Photo)); // accesso a Drive scaduto: subito l'icona
  g.flow.boot(Boot::Timer, BatteryLevel::Low, false, g.now);
  CHECK(g.flow.next(c));
  g.flow.source_unreachable(Problem::DriveLogin, g.now);
  EXPECT(g.run(), "Stessa Dormi");
  CHECK(g.flow.badges() == (kBadgeDrive | kBadgeBattery));

  Frame_ h(at(S::NoPhotos)); // niente da mostrare: diventa un problema
  h.source_down = true;
  h.photo = Problem::DriveUnreachable;
  EXPECT(h.boot(Boot::Timer), "Prossima Problema Dormi");
}

static void test_battery() {
  Frame_ f(at(S::Photo));
  EXPECT(f.boot(Boot::Timer, BatteryLevel::Empty), "Batteria Dormi");
  CHECK(f.flow.sleep_seconds() == 6 * 3600);
  EXPECT(f.boot(Boot::Timer, BatteryLevel::Empty), "Dormi");
  EXPECT(f.wake(Gesture::Short, BatteryLevel::Empty), "Errore Dormi");
  EXPECT(f.wake(Gesture::Long, BatteryLevel::Empty), "Errore Dormi");
  EXPECT(f.wake(Gesture::Short, BatteryLevel::Empty, true), "Stessa WiFiCasa"); // cavo collegato
  Frame_ g(at(S::Battery));
  EXPECT(g.boot(Boot::Timer, BatteryLevel::Ok), "Stessa Dormi");
  Frame_ h(at(S::Photo)); // si scarica mentre Collegati è aperta
  h.wake(Gesture::Long);
  h.flow.battery(BatteryLevel::Empty, h.now);
  EXPECT(h.run(), "Batteria SpegniRete Dormi");
  Frame_ u;
  u.boot(Boot::PowerOn, BatteryLevel::Empty);
  CHECK(u.shown() == S::Battery);
  EXPECT(u.boot(Boot::Timer, BatteryLevel::Ok), "ReteMia Benvenuto"); // non ancora configurata
}

static void test_usb() {
  Frame_ f(at(S::Photo));
  f.flow.clock(12 * 60);
  EXPECT(f.wake(Gesture::None, BatteryLevel::Ok, true), "WiFiCasa"); // sveglia e raggiungibile, foto invariata
  EXPECT(f.wait(3600), "");
  EXPECT(f.wait(3 * 3600), "Prossima");
  FlowConfig fast;
  fast.interval_s = 900;
  f.flow.configure(fast, f.now);
  EXPECT(f.wait(899), "");
  EXPECT(f.wait(1), "Prossima");
  EXPECT(f.gesture(Gesture::Long), "Collegati"); // la rete c'è già
  EXPECT(f.wait(600), "Stessa");
  f.flow.usb(false, f.now);
  EXPECT(f.run(), "SpegniRete Dormi");

  Frame_ g(at(S::Photo)); // il WiFi di casa manca: si riprova ogni 5 minuti
  g.home = false;
  EXPECT(g.wake(Gesture::None, BatteryLevel::Ok, true), "WiFiCasa");
  EXPECT(g.wait(299), "");
  EXPECT(g.wait(1), "WiFiCasa");
  EXPECT(g.gesture(Gesture::Long), "WiFiCasa ReteMia Collegati");
  g.home = true;
  EXPECT(g.gesture(Gesture::Short), "Stessa SpegniRete"); // finito, si torna a cercare la rete di casa
  EXPECT(g.wait(300), "WiFiCasa");

  Frame_ h(at(S::Photo)); // gesto durante il collegamento in sottofondo
  h.flow.boot(Boot::Button, BatteryLevel::Ok, true, h.now);
  h.flow.gesture(Gesture::None, h.now);
  EXPECT(h.run(true), "WiFiCasa");
  h.flow.gesture(Gesture::Short, h.now);
  EXPECT(h.run(), "");
  h.flow.home_joined(h.now, true);
  EXPECT(h.run(), "Prossima");
}

static void test_queue_and_upload() {
  Frame_ f(at(S::Photo));
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  f.flow.gesture(Gesture::Short, f.now);
  EXPECT(f.run(true), "Prossima");
  f.flow.gesture(Gesture::Short, f.now); // tre pressioni durante il refresh: ne vale una
  f.flow.gesture(Gesture::Short, f.now);
  f.flow.gesture(Gesture::Short, f.now);
  EXPECT(f.run(), "");
  f.flow.drawn(f.now += 27);
  EXPECT(f.run(), "Prossima Dormi");

  f.wake(Gesture::Long);
  f.flow.upload(true, f.now);
  EXPECT(f.gesture(Gesture::Short), "Errore");
  EXPECT(f.wait(1200), "");
  f.flow.upload(false, f.now);
  EXPECT(f.run(), "");
  EXPECT(f.wait(600), "SpegniRete Stessa Dormi");
}

// Il messaggio aperto con NEXT resta un'ora, poi torna la foto.
static void test_photo_returns() {
  Frame_ f(at(S::NoPhotos));
  f.wake(Gesture::Short); // ora c'è una foto corrente
  f.copy = true;
  f.photo = Problem::CardMissing;
  EXPECT(f.wake(Gesture::Short), "Prossima Problema Dormi");
  CHECK(f.flow.sleep_seconds() == 3600);
  EXPECT(f.wake(Gesture::Short), "Prossima Errore Dormi"); // chi riprova lo rivede
  EXPECT(f.boot(Boot::Timer), "Prossima Stessa Dormi");
  CHECK(f.shown() == S::Photo && f.flow.badges() == kBadgeCard);
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi");
  f.wake(Gesture::Short);
  f.copy = false; // nemmeno la copia si legge: resta il problema, senza insistere
  EXPECT(f.boot(Boot::Timer), "Prossima Stessa Dormi");
  CHECK(f.shown() == S::Problem);
  EXPECT(f.boot(Boot::Timer), "Prossima Dormi");

  Frame_ u(at(S::NoPhotos)); // lo stesso via USB
  u.wake(Gesture::Short, BatteryLevel::Ok, true);
  u.copy = true;
  u.photo = Problem::CardMissing;
  EXPECT(u.gesture(Gesture::Short), "Prossima Problema");
  EXPECT(u.wait(3599), "");
  EXPECT(u.wait(1), "Prossima Stessa");
}

// SD tolta mentre c'è una foto: se il cambio parte da solo la foto resta, poi compare un'icona.
static void test_card_removed() {
  for (Problem p : {Problem::CardMissing, Problem::CardUnreadable, Problem::PhotosUnreadable}) {
    Frame_ f(at(S::Photo));
    Command c;
    for (int i = 1; i <= 5; i++) {
      f.flow.boot(Boot::Timer, BatteryLevel::Ok, false, f.now);
      CHECK(f.flow.next(c) && c == C::ShowNextPhoto);
      f.flow.photo_failed(p, f.now);
      EXPECT(f.run(), i == 3 ? "Stessa Dormi" : "Dormi");
      CHECK(f.shown() == S::Photo && f.flow.badges() == (i >= 3 ? kBadgeCard : 0));
    }
    f.photo = p;
    EXPECT(f.wake(Gesture::Short), "Prossima Problema Dormi");
    f.photo = Problem::None; // SD rimessa
    f.flow.source_ok();
    EXPECT(f.wake(Gesture::Short), "Prossima Dormi");
    CHECK(f.flow.badges() == 0);
  }
}

static void test_reset() {
  for (S s : {S::Welcome, S::Photo, S::Connect, S::NoPhotos, S::Problem}) {
    const std::string back = s == S::Welcome ? "ReteMia Benvenuto" : "Stessa Dormi";
    Frame_ f(at(s));
    EXPECT(f.wake(Gesture::Reset), "Conferma");
    CHECK(f.shown() == S::ConfirmReset);
    EXPECT(f.wait(3), "");
    EXPECT(f.gesture(Gesture::Long), "Elimina");
    CHECK(!f.flow.state().configured && f.shown() == S::None);

    Frame_ g(at(s)); // breve annulla
    g.wake(Gesture::Reset);
    EXPECT(g.gesture(Gesture::Short), back);

    Frame_ h(at(s)); // anche non fare nulla annulla
    h.wake(Gesture::Reset);
    EXPECT(h.wait(119), "");
    EXPECT(h.wait(1), back);

    Frame_ r(at(s)); // e anche RST
    r.wake(Gesture::Reset);
    EXPECT(r.boot(Boot::PowerOn), back);
  }
  Frame_ f(at(S::Photo));
  f.flow.boot(Boot::Button, BatteryLevel::Ok, false, f.now);
  f.flow.gesture(Gesture::Reset, f.now);
  EXPECT(f.run(true), "Conferma");
  f.flow.gesture(Gesture::Long, f.now); // premuto prima di vedere la domanda: non vale
  f.flow.drawn(f.now += 27);
  EXPECT(f.run(), "");
  EXPECT(f.wait(2), "");
  EXPECT(f.gesture(Gesture::Long), ""); // iniziato prima che la domanda fosse completa
  EXPECT(f.gesture(Gesture::Reset), ""); // altri 20 secondi non eliminano nulla
  EXPECT(f.gesture(Gesture::None), "");  // pressione annullata: la domanda resta
  CHECK(f.shown() == S::ConfirmReset && f.flow.state().configured);
  f.flow.photos_added(f.now); // quello che arriva dal telefono aspetta
  f.flow.usb(true, f.now);
  EXPECT(f.run(), "");
  EXPECT(f.gesture(Gesture::Short), "Stessa WiFiCasa");

  Frame_ b(at(S::Battery)); // batteria esaurita: serve il cavo
  EXPECT(b.wake(Gesture::Reset, BatteryLevel::Empty), "Errore Dormi");
  EXPECT(b.wake(Gesture::Reset, BatteryLevel::Empty, true), "Conferma");

  Frame_ u(at(S::Photo)); // durante un upload no
  u.wake(Gesture::Long);
  u.flow.upload(true, u.now);
  EXPECT(u.gesture(Gesture::Reset), "Errore");

  Frame_ q(at(S::Photo)); // chiesto durante un refresh, e non viene coperto da una pressione successiva
  q.flow.boot(Boot::Timer, BatteryLevel::Ok, false, q.now);
  q.run(true);
  q.flow.gesture(Gesture::Reset, q.now);
  q.flow.gesture(Gesture::Short, q.now);
  q.flow.drawn(q.now += 27);
  EXPECT(q.run(), "Conferma");
  Frame_ j(at(S::Photo)); // chiesto mentre si collega al WiFi: Collegati non viene disegnata
  j.flow.boot(Boot::Button, BatteryLevel::Ok, false, j.now);
  j.flow.gesture(Gesture::Long, j.now);
  EXPECT(j.run(true), "WiFiCasa");
  j.flow.gesture(Gesture::Reset, j.now);
  j.flow.home_joined(j.now += 3, true);
  EXPECT(j.run(), "Conferma");
}

static void test_faults() {
  Frame_ f(at(S::Photo)); // il pannello non risponde
  f.panel_ok = false;
  EXPECT(f.boot(Boot::Timer), "Prossima Errore Dormi");
  CHECK(f.flow.sleep_seconds() == 3600);
  f.panel_ok = true;
  EXPECT(f.boot(Boot::Timer), "Stessa Dormi");

  FlowState s = at(S::Photo); // si riavvia sempre mentre carica la foto
  std::string log;
  for (int i = 0; i < 3; i++) {
    Frame_ g(s);
    g.flow.boot(Boot::Crash, BatteryLevel::Ok, false, g.now);
    log += g.run(true) + ";";
    s = g.flow.state();
  }
  EXPECT(log, "Stessa;Stessa;Problema;");
  Frame_ g(s);
  EXPECT(g.boot(Boot::Crash), "Dormi"); // nemmeno Problema si è disegnato: un tentativo ogni ora
  CHECK(g.flow.sleep_seconds() == 3600);
  EXPECT(g.boot(Boot::Timer), "Prossima Dormi");
  CHECK(g.flow.state().crashes == 0);

  FlowState u; // stesso guaio prima della configurazione
  u.crashes = 2;
  Frame_ h(u);
  EXPECT(h.boot(Boot::Crash), "Problema Dormi");
  EXPECT(h.wake(Gesture::Long), "ReteMia Benvenuto");
}

int main() {
  test_button();
  test_schedule();
  test_first_start();
  test_photo();
  test_connect();
  test_no_photos();
  test_problem();
  test_source_unreachable();
  test_battery();
  test_usb();
  test_queue_and_upload();
  test_card_removed();
  test_photo_returns();
  test_reset();
  test_faults();
  return test_result();
}
