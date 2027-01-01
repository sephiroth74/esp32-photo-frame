// Google Drive: what the frame asks Google, and how to read the answers. Nothing here uses the network: that is
// firmware/src/network/drive.cpp. How people sign in is described in docs/GOOGLE_DRIVE.md.
#pragma once
#include "photoframe/base.h"
#include <initializer_list>

namespace pf {

constexpr size_t kMostDriveId = 80, kMostDriveName = 128; // also the zero at the end

// The Drive that people connected, as the pages see it: nothing that opens it.
struct DriveLink {
  enum class State : uint8_t {
    None,    // this firmware has no key to ask Google for anything
    Off,     // nobody has signed in
    On,
    Expired, // Google no longer accepts the authorization: people have to sign in again
  };
  State state = State::None;
  char account[kMostDriveName] = "";     // "mario.rossi@example.com"
  char folder[kMostDriveId] = "";        // the one with the photos; empty = not chosen yet
  char folder_name[kMostDriveName] = ""; // the same, as people see it
};

// Who asks: the app registered with Google. The secret is the same in every frame, and alone it opens nothing.
struct DriveKey {
  const char *id, *secret;
  const char *back; // the page of the public website that takes people back to the frame
};

// ---- Signing in ----
//
// The browser of the phone goes to Google with the state, and comes back with the same state and a code. The code is worth
// nothing without the verifier, which never leaves the frame (PKCE, RFC 7636).

struct DriveSignIn {
  char state[96] = "";    // 22 characters that nobody can guess, a dot, and the address of the frame: see site/src/back.js
  char verifier[44] = "";
};
// random: bytes that nobody can guess. host: how the page reached the frame, "192.168.1.40" or "photoframe-a7.local:80". false
// if it cannot be the address of a frame.
bool start_sign_in(const uint8_t (&random)[48], const char *host, DriveSignIn &sign_in);
// Where the browser has to go. digest: SHA-256 of the verifier.
bool write_sign_in(const DriveKey &key, const DriveSignIn &sign_in, const uint8_t (&digest)[32], Buffer<char> &address);
// Without the padding. text has room for 4 characters every 3 bytes, and a zero.
void base64url(const uint8_t *data, size_t bytes, char *text);

// ---- Requests ----

struct FormField {
  const char *name, *value;
};
// "start" and then name=value&name=value, percent-encoded: the body of a request, or an address with its question mark. The
// text ends with a zero, included in text.size().
bool write_form(const char *start, std::initializer_list<FormField> fields, Buffer<char> &text);

bool valid_drive_id(const char *id);
// What is in a folder: id of Google, "root" or "shared" (the folders of other people). false if it cannot be one.
bool write_drive_look(const char *folder, Buffer<char> &address);

// ---- Answers ----

enum class DriveAnswer : uint8_t {
  Ok,
  SignIn,      // the authorization is no longer valid, or the code was not the right one
  NoPermission, // people signed in without allowing the frame to read
  Missing,
  Refused,     // Google does not like the request: trying again is useless
  Unreachable, // or it has problems of its own: trying again later may help
};
const char *to_string(DriveAnswer answer);
// From the number of the HTTP answer. 0 or less = there was none.
DriveAnswer drive_answer(int http);

struct DriveTokens {
  char access[2049] = ""; // opens the Drive for about an hour
  char renewal[513] = ""; // gives other ones. Empty = the one already known stays valid
  int seconds = 0;
};
DriveAnswer read_drive_tokens(int http, const char *json, size_t length, DriveTokens &tokens);
bool read_drive_account(const char *json, size_t length, char (&account)[kMostDriveName]);
// From the answer of Google to the one for the page: {"folders":[{"id":"…","name":"2025"}],"photos":12,"more":false}. photos:
// only those that the frame could show. more: there is something else that Google has not sent.
bool write_drive_folder(const char *google, size_t length, Buffer<char> &json);

} // namespace pf
