#include "internal.h"
#include <LittleFS.h>

namespace internal {

bool start() {
  static bool ready = false;
  return ready = ready || LittleFS.begin(true, kFolder, 8, "internal");
}

} // namespace internal
