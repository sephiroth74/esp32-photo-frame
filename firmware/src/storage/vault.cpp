#include "storage/vault.h"
#include <Preferences.h>
#include <esp_random.h>

using namespace pf;

namespace vault {

struct Opened : Preferences {
  explicit Opened(bool writing = false) { begin("frame", !writing); }
  ~Opened() { end(); }
};

bool load_home(JoinRequest &home) {
  Opened memory;
  home = {};
  if (!memory.isKey("network"))
    return false;
  memory.getString("network", home.network, sizeof(home.network));
  memory.getString("password", home.password, sizeof(home.password));
  return *home.network != 0;
}

void save_home(const JoinRequest &home) {
  Opened memory(true);
  memory.putString("network", home.network);
  memory.putString("password", home.password);
}

void forget_home() {
  Opened memory(true);
  memory.remove("network");
  memory.remove("password");
}

const char *hotspot_password() {
  static char password[kPasswordSize] = "";
  if (*password)
    return password;
  Opened memory(true);
  if (!memory.isKey("hotspot") || memory.getString("hotspot", password, sizeof(password)) != sizeof(password)) {
    uint8_t random[8];
    esp_fill_random(random, sizeof(random));
    make_password(random, password);
    memory.putString("hotspot", password);
  }
  return password;
}

void load_sessions(Access::Sessions &sessions) {
  Opened memory;
  if (!memory.isKey("sessions") || memory.getBytes("sessions", &sessions, sizeof(sessions)) != sizeof(sessions))
    sessions = {};
}

void save_sessions(const Access::Sessions &sessions) { Opened(true).putBytes("sessions", &sessions, sizeof(sessions)); }

void erase() { Opened(true).clear(); }

} // namespace vault
