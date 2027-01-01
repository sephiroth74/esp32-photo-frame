#include "photoframe/drive.h"
#include "app/json.h"
#include <algorithm>
#include <cstdio>
#include <cstring>

namespace pf {

static constexpr char kScope[] = "https://www.googleapis.com/auth/drive.readonly";
static constexpr char kFolder[] = "application/vnd.google-apps.folder";

static bool letter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
static bool digit(char c) { return c >= '0' && c <= '9'; }

// ---- Signing in ----

void base64url(const uint8_t *data, size_t bytes, char *text) {
  static constexpr char kDigits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  uint32_t bits = 0;
  int count = 0;
  for (size_t i = 0; i < bytes; i++) {
    bits = bits << 8 | data[i];
    for (count += 8; count >= 6; count -= 6)
      *text++ = kDigits[bits >> (count - 6) & 63];
  }
  if (count)
    *text++ = kDigits[bits << (6 - count) & 63];
  *text = 0;
}

bool start_sign_in(const uint8_t (&random)[48], const char *host, DriveSignIn &sign_in) {
  const size_t length = std::strcspn(host, ":");
  constexpr size_t kRandom = 22;
  if (!length || kRandom + 1 + length >= sizeof(sign_in.state))
    return false;
  for (size_t i = 0; i < length; i++)
    if (!letter(host[i]) && !digit(host[i]) && host[i] != '.' && host[i] != '-')
      return false;
  base64url(random, 16, sign_in.state);
  sign_in.state[kRandom] = '.';
  std::memcpy(sign_in.state + kRandom + 1, host, length);
  sign_in.state[kRandom + 1 + length] = 0;
  base64url(random + 16, 32, sign_in.verifier);
  return true;
}

bool write_sign_in(const DriveKey &key, const DriveSignIn &sign_in, const uint8_t (&digest)[32], Buffer<char> &address) {
  char challenge[44];
  base64url(digest, sizeof(digest), challenge);
  // Without "offline" and "consent" Google may not give what renews the authorization.
  return write_form("https://accounts.google.com/o/oauth2/v2/auth?",
                    {{"client_id", key.id}, {"redirect_uri", key.back}, {"response_type", "code"}, {"scope", kScope},
                     {"access_type", "offline"}, {"prompt", "consent"}, {"state", sign_in.state}, {"code_challenge", challenge},
                     {"code_challenge_method", "S256"}},
                    address);
}

// ---- Requests ----

bool write_form(const char *start, std::initializer_list<FormField> fields, Buffer<char> &text) {
  const auto plain = [](char c) { return letter(c) || digit(c) || (c && std::strchr("-._~", c)); };
  size_t length = std::strlen(start) + 2 * fields.size() + (fields.size() == 0); // an = for each one, an & between them, a zero
  for (const FormField &field : fields) {
    length += std::strlen(field.name);
    for (const char *c = field.value; *c; c++)
      length += plain(*c) ? 1 : 3;
  }
  if (!text.resize(length))
    return false;
  char *to = text.data();
  const auto put = [&](const char *from) {
    const size_t count = std::strlen(from);
    std::memcpy(to, from, count);
    to += count;
  };
  put(start);
  bool first = true;
  for (const FormField &field : fields) {
    if (!first)
      *to++ = '&';
    first = false;
    put(field.name);
    *to++ = '=';
    for (const char *c = field.value; *c; c++) {
      if (plain(*c)) {
        *to++ = *c;
        continue;
      }
      static constexpr char kDigits[] = "0123456789ABCDEF";
      *to++ = '%', *to++ = kDigits[uint8_t(*c) >> 4], *to++ = kDigits[uint8_t(*c) & 15];
    }
  }
  *to = 0;
  return true;
}

bool valid_drive_id(const char *id) {
  const size_t length = std::strlen(id);
  return length > 0 && length < kMostDriveId &&
         std::all_of(id, id + length, [](char c) { return letter(c) || digit(c) || c == '-' || c == '_'; });
}

bool write_drive_look(const char *folder, Buffer<char> &address) {
  if (!valid_drive_id(folder))
    return false;
  char what[kMostDriveId + 100];
  if (std::strcmp(folder, "shared"))
    std::snprintf(what, sizeof(what), "'%s' in parents and trashed = false", folder);
  else
    std::snprintf(what, sizeof(what), "sharedWithMe = true and trashed = false and mimeType = '%s'", kFolder);
  return write_form("https://www.googleapis.com/drive/v3/files?",
                    {{"q", what}, {"pageSize", "300"}, {"orderBy", "folder,name_natural"}, {"fields", "nextPageToken,files(id,name,mimeType)"}},
                    address);
}

// ---- Answers ----

const char *to_string(DriveAnswer answer) {
  static constexpr const char *names[] = {"ok", "sign in again", "no permission", "missing", "refused", "unreachable"};
  return names[int(answer)];
}

DriveAnswer drive_answer(int http) {
  if (http >= 200 && http < 300)
    return DriveAnswer::Ok;
  if (http == 401)
    return DriveAnswer::SignIn;
  if (http == 404)
    return DriveAnswer::Missing;
  // 403 is also how Drive says that there were too many requests.
  return http < 400 || http == 403 || http == 408 || http == 429 || http >= 500 ? DriveAnswer::Unreachable : DriveAnswer::Refused;
}

// Lists are long: their memory comes from allocate(), which on the board leaves to the WiFi the one it needs.
struct JsonMemory final : ArduinoJson::Allocator {
  void *allocate(size_t size) override {
    auto *block = static_cast<size_t *>(pf::allocate(size + kPrefix));
    if (!block)
      return nullptr;
    *block = size;
    return reinterpret_cast<char *>(block) + kPrefix;
  }
  void deallocate(void *pointer) override {
    if (pointer)
      release(static_cast<char *>(pointer) - kPrefix);
  }
  void *reallocate(void *pointer, size_t size) override {
    void *more = allocate(size);
    if (!more || !pointer)
      return more;
    std::memcpy(more, pointer, std::min(size, *reinterpret_cast<size_t *>(static_cast<char *>(pointer) - kPrefix)));
    deallocate(pointer);
    return more;
  }
  static constexpr size_t kPrefix = 16;
};

static bool copy(JsonVariantConst from, char *to, size_t size) {
  const char *text = from.is<const char *>() ? from.as<const char *>() : "";
  const size_t length = std::strlen(text);
  if (!length || length >= size)
    return false;
  std::memcpy(to, text, length + 1);
  return true;
}

DriveAnswer read_drive_tokens(int http, const char *json, size_t length, DriveTokens &tokens) {
  tokens = {};
  JsonDocument document;
  const bool readable = !deserializeJson(document, json, length) && document.is<JsonObjectConst>();
  if (http != 200) {
    const char *error = readable ? document["error"] | "" : "";
    if (!std::strcmp(error, "invalid_grant"))
      return DriveAnswer::SignIn;
    // Here 401 is for the app, not for who signed in.
    return http == 401 || http == 403 ? DriveAnswer::Refused : drive_answer(http);
  }
  if (!readable || !copy(document["access_token"], tokens.access, sizeof(tokens.access)))
    return DriveAnswer::Unreachable;
  copy(document["refresh_token"], tokens.renewal, sizeof(tokens.renewal));
  tokens.seconds = document["expires_in"] | 0;
  return std::strstr(document["scope"] | "", kScope) ? DriveAnswer::Ok : DriveAnswer::NoPermission;
}

bool read_drive_account(const char *json, size_t length, char (&account)[kMostDriveName]) {
  JsonDocument document;
  return !deserializeJson(document, json, length) && copy(document["user"]["emailAddress"], account, sizeof(account));
}

static bool shown_by_the_frame(const char *name, const char *kind) {
  static constexpr char kPrepared[] = ".pfr1";
  const size_t length = std::strlen(name), tail = sizeof(kPrepared) - 1;
  if (length > tail && std::equal(kPrepared, kPrepared + tail, name + length - tail, [](char a, char b) { return a == (b | 0x20); }))
    return true;
  return !std::strncmp(kind, "image/", 6);
}

bool write_drive_folder(const char *google, size_t length, Buffer<char> &json) {
  JsonMemory memory;
  JsonDocument read(&memory), written(&memory);
  if (deserializeJson(read, google, length) || !read["files"].is<JsonArrayConst>())
    return false;
  const JsonArray folders = written["folders"].to<JsonArray>();
  int photos = 0;
  for (const JsonVariantConst file : read["files"].as<JsonArrayConst>()) {
    const char *id = file["id"] | "", *name = file["name"] | "", *kind = file["mimeType"] | "";
    if (std::strcmp(kind, kFolder)) {
      photos += shown_by_the_frame(name, kind);
      continue;
    }
    if (!valid_drive_id(id))
      continue;
    char cut[kMostDriveName]; // as long as the frame can remember it, and not in the middle of a letter
    size_t count = std::min(std::strlen(name), sizeof(cut) - 1);
    while (count && name[count] && (name[count] & 0xC0) == 0x80)
      count--;
    std::memcpy(cut, name, count);
    cut[count] = 0;
    const JsonObject folder = folders.add<JsonObject>();
    folder["id"] = id;
    folder["name"] = cut;
  }
  written["photos"] = photos;
  written["more"] = (read["nextPageToken"] | "")[0] != 0;
  return write_json(written, json);
}

} // namespace pf
