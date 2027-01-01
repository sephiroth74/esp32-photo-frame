// Secrets of the frame: home WiFi, password of its own network, phones that have entered the code. They are kept apart from
// the settings, which can be copied and shared, and only the full reset erases them.
#pragma once
#include "photoframe/web_api.h"

namespace vault {

bool load_home(pf::JoinRequest &home); // false = there is none
void save_home(const pf::JoinRequest &home);
void forget_home();

// Created the first time. To be called when the radio is on: only then the random numbers are really random.
const char *hotspot_password();

void load_sessions(pf::Access::Sessions &sessions);
void save_sessions(const pf::Access::Sessions &sessions);

void erase();

} // namespace vault
