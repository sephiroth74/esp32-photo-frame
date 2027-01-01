// Secrets of the frame: home WiFi, password of its own network, phones that have entered the code, sign-in to Google. They are
// kept apart from the settings, which can be copied and shared, and the full reset erases them.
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

// The Drive that people connected, with the chosen folder. renewal is what opens it: it must never be shown or sent to anybody
// but Google. Empty = it is no longer valid.
struct DriveAccess {
  char renewal[sizeof(pf::DriveTokens::renewal)] = "";
  char account[pf::kMostDriveName] = "";
  char folder[pf::kMostDriveId] = "", folder_name[pf::kMostDriveName] = "";
};
bool load_drive(DriveAccess &access); // false = nobody has signed in
void save_drive(const DriveAccess &access);
void forget_drive();

void erase();

} // namespace vault
