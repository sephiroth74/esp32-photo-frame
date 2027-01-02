#include "network/drive.h"
#include "drive_key.h"
#include "storage/vault.h"
#include <Arduino.h>
#include <algorithm>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_random.h>
#include <mbedtls/sha256.h>
#include <memory>
#include <mutex>
#include <new>

using namespace pf;

namespace drive {

constexpr int kPatienceMs = 10000;
constexpr uint32_t kIdleMs = 15000; // a secure connection takes about 45 KB, and opening it about one second
constexpr size_t kShort = 8 * 1024, kLong = 512 * 1024; // the longest answers
constexpr char kTokens[] = "https://oauth2.googleapis.com/token";

static std::mutex busy;  // who is talking to Google
static std::mutex guard; // for what follows, and never held while waiting for the network
static DriveLink known;
static bool loaded = false;
static DriveSignIn pending;

static uint32_t now() { return uint32_t(esp_timer_get_time() / 1000000); }

// ---- What the pages see ----

static void tell(const vault::DriveAccess &access) {
  std::lock_guard lock(guard);
  loaded = true;
  known.state = !*access.account ? DriveLink::State::Off : *access.renewal ? DriveLink::State::On : DriveLink::State::Expired;
  strlcpy(known.account, access.account, sizeof(known.account));
  strlcpy(known.folder, access.folder, sizeof(known.folder));
  strlcpy(known.folder_name, access.folder_name, sizeof(known.folder_name));
}

DriveLink link() {
  if (!kHasDriveKey)
    return {};
  {
    std::lock_guard lock(guard);
    if (loaded)
      return known;
  }
  const std::unique_ptr<vault::DriveAccess> access(new (std::nothrow) vault::DriveAccess);
  if (access) {
    vault::load_drive(*access);
    tell(*access);
  }
  std::lock_guard lock(guard);
  return known;
}

// ---- Talking to Google ----

static esp_http_client_handle_t client = nullptr;
static uint32_t used_at = 0;
static Buffer<char> access_token; // for about an hour, and only in this memory
static uint32_t valid_until = 0;

static void hang_up() {
  if (client)
    esp_http_client_cleanup(client);
  client = nullptr;
}

void rest(bool now) {
  if (!client || (!now && millis() - used_at < kIdleMs))
    return;
  std::unique_lock lock(busy, std::defer_lock);
  if (now)
    lock.lock();
  else if (!lock.try_lock())
    return; // it is in use
  hang_up();
}

// What to ask, and how much to read at most.
struct Request {
  const char *what; // for the serial port
  const char *url;
  const char *form = nullptr; // the body of a POST, for the addresses that give or cancel an authorization
  bool with_permission = true; // it opens the Drive. Only addresses of the Drive may know it
  size_t most = kShort;
};

// One request on the connection that is open, or on a new one. Returns the number of the HTTP answer, or 0. The answer ends with
// a zero, which is not counted.
template <typename Byte> static int exchange(const Request &request, Buffer<Byte> &answer, size_t &length) {
  if (!client) {
    esp_http_client_config_t config = {};
    config.url = request.url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = kPatienceMs;
    config.buffer_size = 4096;
    config.buffer_size_tx = 512 + sizeof(DriveTokens::access);
    config.disable_auto_redirect = true;
    config.keep_alive_enable = true;
    client = esp_http_client_init(&config);
  }
  if (!client || esp_http_client_set_url(client, request.url) != ESP_OK)
    return 0;
  const char *form = request.form;
  esp_http_client_set_method(client, form ? HTTP_METHOD_POST : HTTP_METHOD_GET);
  esp_http_client_delete_header(client, "Authorization");
  esp_http_client_delete_header(client, "Content-Type");
  if (form) {
    esp_http_client_set_header(client, "Content-Type", "application/x-www-form-urlencoded");
  } else if (request.with_permission) {
    Buffer<char> bearer;
    if (!bearer.resize(access_token.size() + 8))
      return 0;
    snprintf(bearer.data(), bearer.size(), "Bearer %s", access_token.data());
    esp_http_client_set_header(client, "Authorization", bearer.data());
  }
  const int bytes = form ? int(strlen(form)) : 0;
  if (esp_http_client_open(client, bytes) != ESP_OK || (bytes && esp_http_client_write(client, form, bytes) != bytes))
    return 0;
  const int64_t announced = esp_http_client_fetch_headers(client); // 0 = the length is not known before the end
  constexpr int kTooLong = 413;
  if (announced < 0 || !answer.resize(std::min(announced ? size_t(announced) : 64 * 1024, request.most) + 1))
    return 0;
  if (size_t(announced) > request.most) {
    hang_up();
    return kTooLong;
  }
  length = 0;
  while (true) {
    if (length + 1 == answer.size()) {
      if (esp_http_client_is_complete_data_received(client))
        break;
      if (length == request.most) {
        hang_up();
        return kTooLong;
      }
      if (!answer.extend(std::min(2 * length, request.most) + 1))
        return 0;
    }
    const int read = esp_http_client_read(client, reinterpret_cast<char *>(answer.data()) + length, int(std::min(answer.size() - 1 - length, size_t(16 * 1024))));
    if (read < 0)
      return 0;
    if (read == 0)
      break;
    length += size_t(read);
  }
  answer[length] = 0;
  return esp_http_client_is_complete_data_received(client) ? esp_http_client_get_status_code(client) : 0;
}

template <typename Byte> static int ask(const Request &request, Buffer<Byte> &answer, size_t &length) {
  const uint32_t from = millis();
  const bool open = client;
  int http = exchange(request, answer, length);
  if (http == 0 && open) { // Google may have closed it in the meantime
    hang_up();
    http = exchange(request, answer, length);
  }
  if (http == 0)
    hang_up();
  used_at = millis();
  Serial.printf("Drive: %s, answer %d, %u bytes, %u ms, %u KB free\n", request.what, http, unsigned(http ? length : 0), unsigned(used_at - from),
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  return http;
}

static DriveAnswer ask_tokens(const char *what, std::initializer_list<FormField> fields, DriveTokens &tokens) {
  Buffer<char> form, answer;
  size_t length = 0;
  if (!write_form("", fields, form))
    return DriveAnswer::Unreachable;
  const int http = ask({.what = what, .url = kTokens, .form = form.data()}, answer, length);
  const DriveAnswer result = read_drive_tokens(http, answer.data(), length, tokens);
  if (result != DriveAnswer::Ok)
    return result;
  if (!access_token.resize(strlen(tokens.access) + 1))
    return DriveAnswer::Unreachable;
  strcpy(access_token.data(), tokens.access);
  valid_until = now() + uint32_t(std::max(tokens.seconds - 60, 0));
  return result;
}

static void forget_token() {
  access_token.resize(0);
  valid_until = 0;
}

// What opens the Drive, renewed if it is too old.
static DriveAnswer open_drive() {
  if (access_token.size() && now() < valid_until)
    return DriveAnswer::Ok;
  const std::unique_ptr<vault::DriveAccess> access(new (std::nothrow) vault::DriveAccess);
  const std::unique_ptr<DriveTokens> tokens(new (std::nothrow) DriveTokens);
  if (!access || !tokens)
    return DriveAnswer::Unreachable;
  if (!vault::load_drive(*access) || !*access->renewal)
    return DriveAnswer::SignIn;
  const DriveAnswer result = ask_tokens("renewal", {{"client_id", kDriveKey.id}, {"client_secret", kDriveKey.secret},
                                                    {"refresh_token", access->renewal}, {"grant_type", "refresh_token"}}, *tokens);
  if (result == DriveAnswer::SignIn) {
    access->renewal[0] = 0; // it will never work again
    vault::save_drive(*access);
    tell(*access);
  } else if (result == DriveAnswer::Ok && *tokens->renewal) {
    strlcpy(access->renewal, tokens->renewal, sizeof(access->renewal));
    vault::save_drive(*access);
  }
  return result;
}

template <typename Byte> static DriveAnswer read_drive(const Request &request, Buffer<Byte> &answer, size_t &length) {
  for (const bool again : {false, true}) {
    if (const DriveAnswer opened = open_drive(); opened != DriveAnswer::Ok)
      return opened;
    const DriveAnswer result = drive_answer(ask(request, answer, length));
    if (result != DriveAnswer::SignIn || again)
      return result;
    forget_token(); // it was cancelled before its time
  }
  return DriveAnswer::SignIn;
}

// ---- Signing in and out ----

bool start(const char *host, Buffer<char> &address) {
  uint8_t random[48], digest[32];
  esp_fill_random(random, sizeof(random));
  DriveSignIn sign_in;
  if (!kHasDriveKey || !start_sign_in(random, host, sign_in) ||
      mbedtls_sha256(reinterpret_cast<const uint8_t *>(sign_in.verifier), strlen(sign_in.verifier), digest, 0) ||
      !write_sign_in(kDriveKey, sign_in, digest, address))
    return false;
  std::lock_guard lock(guard);
  pending = sign_in;
  return true;
}

DriveAnswer finish(const char *state, const char *code) {
  std::lock_guard working(busy);
  DriveSignIn sign_in;
  {
    std::lock_guard lock(guard);
    if (!*pending.state || strcmp(pending.state, state))
      return DriveAnswer::Missing;
    std::swap(sign_in, pending); // it is good only once
  }
  const std::unique_ptr<vault::DriveAccess> access(new (std::nothrow) vault::DriveAccess), before(new (std::nothrow) vault::DriveAccess);
  const std::unique_ptr<DriveTokens> tokens(new (std::nothrow) DriveTokens);
  Buffer<char> answer;
  size_t length = 0;
  if (!access || !before || !tokens)
    return DriveAnswer::Unreachable;
  forget_token(); // of who was there before
  DriveAnswer result = ask_tokens("sign-in", {{"client_id", kDriveKey.id}, {"client_secret", kDriveKey.secret}, {"code", code},
                                              {"code_verifier", sign_in.verifier}, {"redirect_uri", kDriveKey.back},
                                              {"grant_type", "authorization_code"}}, *tokens);
  if (result != DriveAnswer::Ok)
    return result;
  result = drive_answer(ask({.what = "account", .url = "https://www.googleapis.com/drive/v3/about?fields=user%28emailAddress%29"}, answer, length));
  if (result == DriveAnswer::Ok && (!*tokens->renewal || !read_drive_account(answer.data(), length, access->account)))
    result = DriveAnswer::Refused;
  if (result != DriveAnswer::Ok) {
    forget_token();
    return result;
  }
  strlcpy(access->renewal, tokens->renewal, sizeof(access->renewal));
  if (vault::load_drive(*before) && !strcmp(before->account, access->account)) { // the same as before: the folder is still good
    strlcpy(access->folder, before->folder, sizeof(access->folder));
    strlcpy(access->folder_name, before->folder_name, sizeof(access->folder_name));
  }
  vault::save_drive(*access);
  tell(*access);
  return result;
}

DriveAnswer sign_out() {
  std::lock_guard working(busy);
  const std::unique_ptr<vault::DriveAccess> access(new (std::nothrow) vault::DriveAccess);
  Buffer<char> form, answer;
  size_t length = 0;
  DriveAnswer result = DriveAnswer::Unreachable;
  if (access && vault::load_drive(*access) && !*access->renewal)
    result = DriveAnswer::Ok; // there is nothing left to cancel
  else if (access && write_form("", {{"token", access->renewal}}, form)) {
    const int http = ask({.what = "sign-out", .url = "https://oauth2.googleapis.com/revoke", .form = form.data()}, answer, length);
    result = http == 400 ? DriveAnswer::Ok : drive_answer(http); // 400 = it had already been cancelled
  }
  vault::forget_drive();
  forget_token();
  tell({});
  return result;
}

// ---- The folder ----

DriveAnswer look(const char *folder, Buffer<char> &json) {
  Buffer<char> address, answer;
  size_t length = 0;
  if (!write_drive_look(folder, address))
    return DriveAnswer::Missing;
  std::lock_guard working(busy);
  const DriveAnswer result = read_drive({.what = "folder", .url = address.data(), .most = kLong}, answer, length);
  return result != DriveAnswer::Ok || write_drive_folder(answer.data(), length, json) ? result : DriveAnswer::Unreachable;
}

bool choose(const char *folder, const char *name) {
  std::lock_guard working(busy);
  const std::unique_ptr<vault::DriveAccess> access(new (std::nothrow) vault::DriveAccess);
  if (!valid_drive_id(folder) || !access || !vault::load_drive(*access))
    return false;
  strlcpy(access->folder, folder, sizeof(access->folder));
  strlcpy(access->folder_name, name, sizeof(access->folder_name));
  vault::save_drive(*access);
  tell(*access);
  return true;
}

// ---- The photos ----

DriveAnswer get(const char *url, bool with_permission, size_t most, Buffer<uint8_t> &data, size_t &length) {
  std::lock_guard working(busy);
  const Request request = {.what = with_permission ? "photos" : "small copy", .url = url, .with_permission = with_permission, .most = most};
  return with_permission ? read_drive(request, data, length) : drive_answer(ask(request, data, length));
}

} // namespace drive
