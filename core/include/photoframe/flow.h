// Comportamento della cornice: pulsante, schermate, tempi. Nessun codice hardware, così si prova sul computer.
// La descrizione per chi usa la cornice è in docs/DEVICE_UX.md.
#pragma once
#include <cstdint>

namespace pf {

// --- Pulsante ---------------------------------------------------------------------------------------------------

enum class Gesture : uint8_t { None, Short, Long, Reset };
enum class Led : uint8_t { Off, White, Blue, RedBlink, Red };

constexpr uint32_t kLongPressMs = 3000;
constexpr uint32_t kCancelPressMs = 10000;
constexpr uint32_t kResetPressMs = 20000;
constexpr uint32_t kDebounceMs = 30;
constexpr uint32_t kFlashMs = 150; // lampo che conferma la pressione

// Riconosce i gesti da quanto resta premuto. Dopo un risveglio da pulsante si chiama press() con l'istante del risveglio.
class Button {
public:
  void press(uint32_t now_ms);
  Gesture release(uint32_t now_ms); // Short o Long; None se troppo breve o annullato
  Gesture poll(uint32_t now_ms);    // Reset, una volta sola, allo scadere dei 20 secondi: apre la schermata di conferma
  Led led(uint32_t now_ms) const;
  bool pressed() const { return pressed_; }

private:
  uint32_t since_ = 0;
  bool pressed_ = false, fired_ = false;
};

// --- Schermate --------------------------------------------------------------------------------------------------

enum class Screen : uint8_t { None, Welcome, Photo, Connect, NoPhotos, Problem, Battery, ConfirmReset };

enum class Problem : uint8_t {
  None,
  CardMissing,
  CardUnreadable,
  PhotosUnreadable,
  Network,
  DriveLogin,
  DriveUnreachable,
  Internal,
};
const char *problem_code(Problem problem); // "SD-01"

enum Badge : uint8_t { kBadgeBattery = 1, kBadgeWifi = 2, kBadgeDrive = 4, kBadgeCard = 8 };

enum class BatteryLevel : uint8_t { Ok, Low, Empty };

enum class Boot : uint8_t { PowerOn, Timer, Button, Crash }; // PowerOn anche dopo RST; Crash anche se manca corrente

// Come raggiungere la cornice: rete di casa, rete creata dalla cornice, o rete della cornice perché quella di casa manca.
enum class Link : uint8_t { Home, Hotspot, HotspotHomeLost };

struct FlowConfig {
  uint32_t interval_s = 4 * 3600;
  bool night = true;
  uint16_t night_start = 23 * 60, night_end = 7 * 60; // minuti dalla mezzanotte
};

// Secondi al prossimo cambio di foto; di notte si aspetta il mattino. minute_of_day < 0 = ora sconosciuta.
uint32_t seconds_to_next_photo(const FlowConfig &config, int minute_of_day);

// Quello che la cornice deve fare. Il firmware esegue i comandi in ordine e risponde con gli eventi.
enum class Command : uint8_t {
  ShowNextPhoto, // carica e disegna; poi drawn(), photo_failed() o source_unreachable()
  ShowSamePhoto,
  DrawWelcome, // questi rispondono tutti con drawn()
  DrawConnect,
  DrawNoPhotos,
  DrawProblem,
  DrawBattery,
  DrawConfirmReset,
  JoinHome,     // risponde home_joined() o home_failed()
  StartHotspot, // crea la rete della cornice
  StopNetwork,
  SignalOk,     // lampo blu: gesto accettato, ma sul display non cambia nulla
  SignalFailure, // tre lampi rossi: ho riprovato e non è cambiato nulla, oppure adesso non posso
  FactoryReset, // elimina tutto e riavvia
  Sleep,        // sleep_seconds(); 0 = finché non si preme il pulsante
};

// Va salvato durante il sonno e in memoria permanente: dopo RST la memoria del sonno è persa.
struct FlowState {
  Screen shown = Screen::None; // cosa c'è sul display
  Problem problem = Problem::None;
  bool configured = false; // configurazione iniziale completata
  bool home_wifi = false;  // false = si usa senza WiFi di casa
  uint8_t failures = 0;    // tentativi di fila senza raggiungere la sorgente
  Problem failing = Problem::None; // perché
  bool has_photo = false;          // c'è una foto corrente a cui tornare
  Link shown_link = Link::Home; // rete indicata dalla schermata sul display
  uint8_t crashes = 0;          // riavvii anomali di fila, senza riuscire a disegnare nulla
};

class Flow {
public:
  using State = FlowState;

  static constexpr uint32_t kIdleSeconds = 10 * 60;
  static constexpr uint32_t kConfirmSeconds = 2 * 60; // poi il reset completo si annulla da solo
  static constexpr uint32_t kProblemRetrySeconds = 3600;
  static constexpr uint32_t kBatteryRetrySeconds = 6 * 3600;
  static constexpr uint32_t kJoinRetrySeconds = 5 * 60; // via USB, se il WiFi di casa non risponde
  static constexpr uint8_t kFailuresBeforeBadge = 3;
  static constexpr uint8_t kCrashesBeforeProblem = 3;

  explicit Flow(const State &state = {}, const FlowConfig &config = {}) : state_(state), config_(config) {}

  // Eventi. now_s è un orologio che non torna indietro. Lasciando il pulsante si chiama sempre gesture(), anche con None:
  // dopo un risveglio è quello che permette di tornare a dormire.
  void boot(Boot cause, BatteryLevel battery, bool usb, uint32_t now_s);
  void gesture(Gesture gesture, uint32_t now_s);
  void drawn(uint32_t now_s);
  void photo_failed(Problem problem, uint32_t now_s); // None = non ci sono foto
  void source_unreachable(Problem problem, uint32_t now_s);
  void source_ok() { state_.failures = 0; }
  void display_failed(uint32_t now_s); // il pannello non risponde
  // same_address: l'indirizzo è quello già scritto sul display.
  void home_joined(uint32_t now_s, bool same_address = false);
  void home_failed(uint32_t now_s);
  void network_lost(uint32_t now_s); // la rete era attiva ed è caduta
  void setup_done(bool home_wifi, uint32_t now_s); // configurazione completata dal telefono
  void close_requested(uint32_t now_s);            // "Fine" dal telefono
  void photos_added(uint32_t now_s);
  void photo_chosen(uint32_t now_s); // "Mostra ora": la foto corrente è già quella scelta
  void activity(uint32_t now_s) { last_activity_ = now_s; }
  void upload(bool active, uint32_t now_s);
  void battery(BatteryLevel level, uint32_t now_s);
  void usb(bool connected, uint32_t now_s);
  void tick(uint32_t now_s);
  void clock(int minute_of_day) { minute_of_day_ = minute_of_day; } // da chiamare prima degli altri eventi
  void configure(const FlowConfig &config, uint32_t now_s);

  // Prossimo comando; false se non c'è altro da fare per ora.
  bool next(Command &command);

  const State &state() const { return state_; }
  Link link() const { return link_; }
  uint8_t badges() const;
  uint32_t sleep_seconds() const { return sleep_seconds_; }
  bool busy() const { return drawing_ != Screen::None; }

private:
  void push(Command command);
  void draw(Screen screen, Command command);
  void show_photo(bool next);
  void open_connection(Screen screen);
  void draw_waiting();
  void close_connection();
  void keep_photo(Problem problem, uint32_t now_s);
  void finish_setup();
  void change_photo();
  void show_battery();
  void stop_network();
  void resume();
  void proceed(uint32_t now_s);
  void apply(Gesture gesture, uint32_t now_s);
  void answer_reset(Gesture gesture, uint32_t now_s);
  void settle(uint32_t now_s);
  void sleep(uint32_t seconds);
  bool flat() const { return battery_ == BatteryLevel::Empty && !usb_; }
  bool occupied() const { return asleep_ || busy() || joining_ || uploading_ || awaiting_gesture_; }

  State state_;
  FlowConfig config_;
  BatteryLevel battery_ = BatteryLevel::Ok;
  bool usb_ = false, uploading_ = false, network_ = false, joining_ = false;
  Screen drawing_ = Screen::None; // refresh in corso
  Screen waiting_ = Screen::None; // schermata da aprire quando la rete risponde
  Gesture queued_ = Gesture::None;
  Link link_ = Link::Home;
  int minute_of_day_ = -1;
  uint32_t last_activity_ = 0, photo_since_ = 0, photo_wait_ = 0, sleep_seconds_ = 0, retry_join_at_ = 0;
  bool asleep_ = false;
  bool asked_ = false;      // l'ultima azione viene da un gesto: chi l'ha fatto aspetta una risposta
  bool new_address_ = false;
  bool session_ = false;    // qualcuno sta usando la cornice dal telefono: non si dorme finché non finisce
  bool awaiting_gesture_ = false; // svegliata dal pulsante, che è ancora premuto
  // Richieste arrivate mentre la cornice era occupata.
  bool new_photos_ = false, chosen_ = false, closing_ = false, setup_pending_ = false;

  static constexpr int kQueue = 8;
  Command queue_[kQueue] = {};
  uint8_t head_ = 0, count_ = 0;
};

} // namespace pf
