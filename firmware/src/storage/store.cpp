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
constexpr uint32_t kForgetMs = 30 * 1000;

static Turn turn; // for the memory of the frame: the card has its own
static std::atomic<bool> drive_on_card{false};

static bool make(const char *folder) { return mkdir(folder, 0777) == 0 || errno == EEXIST; }

const char *folder(Source source) {
  return source == Source::Card ? card::kFolder : source == Source::Internal ? internal::kPhotos : drive_on_card ? kOnCard : kInside;
}

bool on_card(Source source) { return source == Source::Card || (source == Source::Drive && drive_on_card); }

static card::State start_internal(uint32_t longest_ms, bool (*ready)()) {
  card::stop();
  if (!turn.take(longest_ms))
    return card::State::Busy;
  if (ready())
    return card::State::Ready;
  turn.leave();
  return card::State::Unreadable;
}

static card::State start_drive(uint32_t longest_ms) {
  static std::atomic<uint32_t> missing_at{0}; // looking for a card that is not there takes a while
  const bool missing = missing_at && millis() - missing_at < kForgetMs;
  if (HAS_CARD && !turn.mine() && !missing) {
    const card::State state = card::start(longest_ms);
    if (state == card::State::Busy)
      return state;
    if (state == card::State::Ready && make(kCopies) && make(kOnCard)) {
      drive_on_card = true;
      return state;
    }
    card::stop(); // it is write-protected
    missing_at = millis() | 1;
  }
  const card::State state = start_internal(longest_ms, [] { return internal::start() && make(kInside); });
  if (state == card::State::Ready)
    drive_on_card = false;
  return state;
}

card::State start(Source source, uint32_t longest_ms) {
  if (source == Source::Internal)
    return start_internal(longest_ms, internal::start_photos);
  if (source == Source::Drive)
    return start_drive(longest_ms);
  turn.leave();
  return card::start(longest_ms);
}

void stop() {
  card::stop();
  turn.leave();
}

bool wanted() { return card::wanted() || turn.wanted(); }

bool fits(Source source, size_t bytes) { return source != Source::Internal || bytes <= internal::room(); }

Library library(const Settings &settings, Library::Convert convert) {
  Library::Config config = library_config(settings, *find_panel(PF_PANEL), folder(settings.source), convert, kPhotoLimits);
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
