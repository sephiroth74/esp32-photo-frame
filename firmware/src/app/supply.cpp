#include "app/supply.h"
#include "board/photo.h"
#include "network/drive.h"
#include "storage/internal.h"
#include "storage/store.h"
#include <Arduino.h>
#include <ctime>

using namespace pf;

namespace supply {

// The board, as DrivePhotos sees it.
struct Board final : DriveHost {
  bool (*ask)() = nullptr;

  const char *open() override { return store::start(Source::Drive) == card::State::Ready ? store::folder(Source::Drive) : nullptr; }
  void close() override { store::stop(); }
  size_t room() override {
    constexpr uint64_t kLeaveFree = 100 * 1048576, kPlenty = 1024 * 1048576; // for the other photos, and for the converted copies
    if (!store::on_card(Source::Drive))
      return internal::room();
    const uint64_t free = card::room();
    return size_t(free > kLeaveFree ? std::min(free - kLeaveFree, kPlenty) : 0);
  }
  DriveAnswer get(const char *address, bool with_permission, size_t most, Buffer<uint8_t> &data, size_t &length) override {
    return drive::get(address, with_permission, most, data, length);
  }
  bool go_on() override { return !ask || ask(); }
};

static DrivePhotos::Config config_for(const Settings &settings, const DriveLink &link) {
  return {link.folder, find_panel(PF_PANEL), settings.order, kPhotoLimits, kConvertsPhotos};
}

bool look(const Settings &settings, const DrivePhotos::Turn &turn, int ahead, DrivePhotos::Stock &stock, bool count) {
  Board board;
  const DriveLink link = drive::link();
  return DrivePhotos(board, config_for(settings, link)).look(turn, ahead, stock, count);
}

DrivePhotos::Outcome fetch(const Settings &settings, const DrivePhotos::Turn &turn, int ahead, bool again, bool (*go_on)()) {
  Board board;
  board.ask = go_on;
  const DriveLink link = drive::link();
  const uint32_t from = millis();
  const time_t now = time(nullptr);
  constexpr time_t kThisCentury = 1700000000;
  const DrivePhotos::Outcome outcome =
      DrivePhotos(board, config_for(settings, link)).fetch(turn, ahead, again, now > kThisCentury ? int64_t(now) : 0);
  Serial.printf("Drive: %d photos downloaded, %s%s, %u ms\n", outcome.downloaded, to_string(outcome.answer),
                outcome.complete ? "" : ", something is left", unsigned(millis() - from));
  return outcome;
}

} // namespace supply
