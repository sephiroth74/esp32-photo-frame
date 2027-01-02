// Google Drive of whoever signed in: read only, and only the folder that they chose. The phone goes to Google and comes back with
// a code; from then on the frame asks Google by itself, always encrypted. How it works is described in docs/GOOGLE_DRIVE.md.
//
// Functions that return an answer use the home WiFi and may take seconds, up to a minute if Google does not respond. They can be
// called from any task with a stack of 16 KB: one at a time does its work, the others wait.
#pragma once
#include "photoframe/drive.h"

namespace drive {

pf::DriveLink link(); // from memory: it takes no time

// Starts a sign-in, and forgets the one before if it was not finished. host: how the page reached the frame. address: where the
// browser has to go.
bool start(const char *host, pf::Buffer<char> &address);
// The browser is back. Missing = that sign-in did not start here, or the frame has restarted in the meantime.
pf::DriveAnswer finish(const char *state, const char *code);
// What is in a folder, for the page: see write_drive_folder().
pf::DriveAnswer look(const char *folder, pf::Buffer<char> &json);
bool choose(const char *folder, const char *name); // false if it cannot be one
// The frame forgets the authorization in any case. The answer says whether Google has cancelled it too.
pf::DriveAnswer sign_out();

// For DrivePhotos: see DriveHost::get().
pf::DriveAnswer get(const char *url, bool with_permission, size_t most, pf::Buffer<uint8_t> &data, size_t &length);

// To be called from time to time by who does the work: after a while the connection is closed, because it takes memory.
void rest(bool now = false);

} // namespace drive
