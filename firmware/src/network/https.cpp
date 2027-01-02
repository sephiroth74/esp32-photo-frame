#include "network/https.h"
#include <Arduino.h>
#include <algorithm>
#include <esp_crt_bundle.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>

using namespace pf;

namespace https {

constexpr int kPatienceMs = 10000;
constexpr uint32_t kIdleMs = 15000; // opening a connection takes about one second

static esp_http_client_handle_t client = nullptr;
static uint32_t used_at = 0;

std::mutex &busy() {
  static std::mutex one;
  return one;
}

static void hang_up() {
  if (client)
    esp_http_client_cleanup(client);
  client = nullptr;
}

void rest(bool now) {
  if (!client || (!now && millis() - used_at < kIdleMs))
    return;
  std::unique_lock lock(busy(), std::defer_lock);
  if (now)
    lock.lock();
  else if (!lock.try_lock())
    return; // it is in use
  hang_up();
}

// One request on the connection that is open, or on a new one. Returns the number of the HTTP answer, or 0. The answer ends with
// a zero, which is not counted.
template <typename Byte> static int exchange(const Request &request, Buffer<Byte> &answer, size_t &length) {
  if (!client) {
    esp_http_client_config_t config = {};
    config.url = request.url;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.timeout_ms = kPatienceMs;
    config.buffer_size = 4096;
    config.buffer_size_tx = 2560; // the authorization of Google takes up to 2 KB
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
  } else if (request.token) {
    Buffer<char> bearer;
    if (!bearer.resize(strlen(request.token) + 8))
      return 0;
    snprintf(bearer.data(), bearer.size(), "Bearer %s", request.token);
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

template <typename Byte> int ask(const Request &request, Buffer<Byte> &answer, size_t &length) {
  const uint32_t from = millis();
  const bool open = client;
  int http = exchange(request, answer, length);
  if (http == 0 && open) { // who answers may have closed it in the meantime
    hang_up();
    http = exchange(request, answer, length);
  }
  if (http == 0)
    hang_up();
  used_at = millis();
  Serial.printf("%s: %s, answer %d, %u bytes, %u ms, %u KB free\n", request.who, request.what, http, unsigned(http ? length : 0), unsigned(used_at - from),
                unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024));
  return http;
}

template int ask(const Request &, Buffer<char> &, size_t &);
template int ask(const Request &, Buffer<uint8_t> &, size_t &);

} // namespace https
