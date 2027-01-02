#include "storage/store.h"
#include "board/photo.h"
#include "hardware.h"
#include "photoframe/drive_photos.h"
#include "storage/internal.h"
#include "storage/turn.h"
#include <Arduino.h>
#include <atomic>
#include <cerrno>
#include <sys/stat.h>

using namespace pf;

namespace store {

// Hidden: for who reads the card with a computer, and for the frame when its photos come from the card, they are not there.
constexpr char kCopies[] = "/sd/.photoframe", kOnCard[] = "/sd/.photoframe/drive", kInside[] = "/internal/drive";
constexpr char kSent[] = "/sd/Photo Frame"; // as in Library::Config
constexpr uint32_t kForgetMs = 30 * 1000;

static Turn turn; // for the memory of the frame: the card has its own
static std::atomic<bool> drive_on_card{false}, phone_on_card{false};
static std::atomic<uint32_t> skip_card_at{0}; // looking for a card that is not there takes a while
static std::atomic<bool> missing{false};

static bool make(const char *folder) { return mkdir(folder, 0777) == 0 || errno == EEXIST; }

const char *folder(Source source) {
  if (source == Source::Drive)
    return drive_on_card ? kOnCard : kInside;
  return on_card(source) ? card::kFolder : internal::kPhotos;
}

bool on_card(Source source) { return source == Source::Card || (source == Source::Drive ? drive_on_card : phone_on_card); }
bool card_missing() { return missing; }
void card_found() { missing = false, skip_card_at = 0; }

static card::State start_internal(uint32_t longest_ms, bool (*ready)()) {
  card::stop();
  if (!turn.take(longest_ms))
    return card::State::Busy;
  if (ready())
    return card::State::Ready;
  turn.leave();
  return card::State::Unreadable;
}

// On the card, or without one in the memory of the frame. there: which of the two.
static card::State start_either(uint32_t longest_ms, std::atomic<bool> &there, bool (*on_card)(), bool (*inside)()) {
  if (HAS_CARD && !turn.mine() && !(skip_card_at && millis() - skip_card_at < kForgetMs)) {
    const card::State state = card::start(longest_ms);
    if (state == card::State::Busy)
      return state;
    missing = state == card::State::Missing;
    if (state == card::State::Ready && on_card()) {
      there = true;
      skip_card_at = 0; // who comes next waits for it, instead of using the memory of the frame
      return state;
    }
    card::stop(); // it is write-protected
    skip_card_at = millis() | 1;
  }
  const card::State state = start_internal(longest_ms, inside);
  if (state == card::State::Ready)
    there = false;
  return state;
}

card::State start(Source source, uint32_t longest_ms) {
  if (source == Source::Internal)
    return start_either(longest_ms, phone_on_card, [] { return make(kSent); }, internal::start_photos);
  if (source == Source::Drive)
    return start_either(longest_ms, drive_on_card, [] { return make(kCopies) && make(kOnCard); }, [] { return internal::start() && make(kInside); });
  turn.leave();
  const card::State state = card::start(longest_ms);
  if (state != card::State::Busy)
    missing = state == card::State::Missing;
  return state;
}

void stop() {
  card::stop();
  turn.leave();
}

bool wanted() { return card::wanted() || turn.wanted(); }

bool fits(Source source, size_t bytes) { return source != Source::Internal || phone_on_card || bytes <= internal::room(); }

Library library(const Settings &settings, Library::Convert convert) {
  Library::Config config = library_config(settings, *find_panel(PF_PANEL), folder(settings.source), convert, kPhotoLimits, on_card(settings.source));
  config.keep_copies = on_card(settings.source);
  return Library(config);
}

void erase_drive(bool everywhere) {
  const auto erase = [](const char *folder) {
    struct stat info;
    if (stat(folder, &info) != 0)
      return;
    const uint32_t from = millis();
    const bool ok = erase_folder(folder);
    Serial.printf("photos of Google Drive in %s %s, %u ms\n", folder, ok ? "deleted" : "NOT deleted", unsigned(millis() - from));
  };
  if (everywhere && HAS_CARD && start(Source::Card) == card::State::Ready)
    erase(kOnCard);
  stop();
  if (start_internal(UINT32_MAX, internal::start) == card::State::Ready)
    erase(kInside);
  stop();
}

} // namespace store
