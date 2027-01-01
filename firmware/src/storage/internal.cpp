#include "storage/internal.h"
#include <LittleFS.h>

namespace internal {

bool start() {
  static bool ready = false;
  return ready = ready || LittleFS.begin(true, kFolder, 8, "internal");
}

void usage(unsigned &used, unsigned &total) {
  used = unsigned(LittleFS.usedBytes() / 1024);
  total = unsigned(LittleFS.totalBytes() / 1024);
}

bool erase() { return LittleFS.format(); }

} // namespace internal
