#include "storage/store.h"
#include "storage/internal.h"
#include "storage/turn.h"

using pf::Source;

namespace store {

static Turn turn; // for the memory of the frame: the card has its own

const char *folder(Source source) { return source == Source::Internal ? internal::kPhotos : card::kFolder; }

card::State start(Source source, uint32_t longest_ms) {
  if (source != Source::Internal) {
    turn.leave();
    return card::start(longest_ms);
  }
  card::stop();
  if (!turn.take(longest_ms))
    return card::State::Busy;
  if (internal::start_photos())
    return card::State::Ready;
  turn.leave();
  return card::State::Unreadable;
}

void stop() {
  card::stop();
  turn.leave();
}

bool wanted() { return card::wanted() || turn.wanted(); }

bool fits(Source source, size_t bytes) { return source != Source::Internal || bytes <= internal::room(); }

} // namespace store
