#include "network/web.h"
#include "board/clock.h"
#include "board/features.h"
#include "board/photo.h"
#include "network/radio.h"
#include "page.h"
#include "storage/card.h"
#include "storage/internal.h"
#include "storage/vault.h"
#include <Arduino.h>
#include <atomic>
#include <esp_http_server.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <memory>
#include <mutex>
#include <new>

using namespace pf;

namespace web {

constexpr size_t kMostBody = 4096;
constexpr uint32_t kMostWait = 1500; // for the card, while the other task is converting a photo

static httpd_handle_t server = nullptr;
static QueueHandle_t requests = nullptr;
static std::atomic<bool> was_touched{false}, busy_trying{false}, sending{false}, redraw_asked{false}, stopping{false};

// Used by both tasks. Never held while sending: a phone that has gone away would stop the frame for seconds.
static std::mutex guard;
static WebStatus known;
static Settings choices;
static PhotoPosition position; // of the photo on the display
static bool chosen = false; // choices has values that the main task has not taken yet
static Access access;
static JoinRequest wanted; // the network being tried, or the last one that worked
static Joining outcome = Joining::No;

static uint32_t now() { return uint32_t(esp_timer_get_time() / 1000000); }
static void post(Request request) { xQueueSend(requests, &request, pdMS_TO_TICKS(100)); }

// ---- Answers ----

static esp_err_t send(httpd_req_t *request, const char *status, const char *json) {
  httpd_resp_set_status(request, status);
  httpd_resp_set_type(request, "application/json");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return httpd_resp_sendstr(request, json);
}
static esp_err_t ok(httpd_req_t *request) { return send(request, "200 OK", "{}"); }
static esp_err_t refuse(httpd_req_t *request) { return send(request, "400 Bad Request", "{}"); }
static esp_err_t send(httpd_req_t *request, bool written, const Buffer<char> &json) {
  return written ? send(request, "200 OK", json.data()) : send(request, "500 Internal Server Error", "{}");
}

static esp_err_t send_page(httpd_req_t *request) {
  char tag[16] = "";
  httpd_resp_set_hdr(request, "ETag", kPageTag);
  httpd_resp_set_hdr(request, "Cache-Control", "no-cache");
  if (httpd_req_get_hdr_value_str(request, "If-None-Match", tag, sizeof(tag)) == ESP_OK && !strcmp(tag, kPageTag)) {
    httpd_resp_set_status(request, "304 Not Modified");
    return httpd_resp_send(request, nullptr, 0);
  }
  httpd_resp_set_type(request, "text/html; charset=utf-8");
  httpd_resp_set_hdr(request, "Content-Encoding", "gzip");
  httpd_resp_set_hdr(request, "X-Frame-Options", "DENY");
  httpd_resp_set_hdr(request, "Referrer-Policy", "no-referrer"); // the address may contain the code
  return httpd_resp_send(request, reinterpret_cast<const char *>(kPage), sizeof(kPage));
}

// ---- Who is asking ----

// Through the network of the frame: whoever is there has already read its password on the display.
static bool from_own_network(httpd_req_t *request) {
  sockaddr_storage address = {};
  socklen_t size = sizeof(address);
  if (!radio::created() || getsockname(httpd_req_to_sockfd(request), reinterpret_cast<sockaddr *>(&address), &size))
    return false;
  char text[16];
  const uint8_t *ip = address.ss_family == AF_INET ? reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in *>(&address)->sin_addr)
                                                   : reinterpret_cast<uint8_t *>(&reinterpret_cast<sockaddr_in6 *>(&address)->sin6_addr) + 12;
  snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  return !strcmp(text, radio::kOwnAddress);
}

static bool has_session(httpd_req_t *request) {
  char token[Access::kTokenSize] = "";
  size_t size = sizeof(token);
  if (httpd_req_get_cookie_val(request, "session", token, &size) != ESP_OK)
    return false;
  std::lock_guard lock(guard);
  return access.allowed(token);
}

static bool asked_to_us(httpd_req_t *request) {
  char host[64] = "", ip[16];
  httpd_req_get_hdr_value_str(request, "Host", host, sizeof(host));
  radio::address(ip);
  const FrameNames names = radio::names();
  return is_our_host(host, names, ip) || (radio::created() && is_our_host(host, names, radio::kOwnAddress));
}

// ---- Requests ----

struct Call {
  httpd_req_t *request;
  const char *body;
  size_t length;
  bool trusted;
};

static esp_err_t get_status(const Call &call) {
  Buffer<char> json;
  bool written;
  {
    std::lock_guard lock(guard);
    WebStatus status = known;
    status.refreshing |= redraw_asked;
    if (!call.trusted)
      status.mode = WebStatus::Mode::Code;
    written = write_status(status, choices, json);
  }
  return send(call.request, written, json);
}

static esp_err_t login(const Call &call) {
  char code[16] = "";
  if (!read_text(call.body, call.length, "code", code, sizeof(code)))
    return refuse(call.request);
  if (call.trusted) // the code may even be an old one
    return ok(call.request);
  char json[40] = "", cookie[120];
  Access::Sessions sessions;
  Access::Answer answer;
  {
    std::lock_guard lock(guard);
    answer = access.enter(code, now());
    if (answer == Access::Answer::Wrong) {
      snprintf(json, sizeof(json), "{\"left\":%d}", access.attempts_left());
    } else if (answer == Access::Answer::Blocked) {
      snprintf(json, sizeof(json), "{\"blocked\":%u}", unsigned(access.blocked_for(now())));
    } else {
      uint8_t random[16];
      esp_fill_random(random, sizeof(random));
      snprintf(cookie, sizeof(cookie), "session=%s; Path=/; Max-Age=31536000; HttpOnly; SameSite=Strict", access.open_session(random));
      sessions = access.sessions();
    }
  }
  if (*json)
    return send(call.request, answer == Access::Answer::Wrong ? "403 Forbidden" : "429 Too Many Requests", json);
  vault::save_sessions(sessions);
  httpd_resp_set_hdr(call.request, "Set-Cookie", cookie);
  return ok(call.request);
}

static esp_err_t change_settings(const Call &call) {
  Buffer<char> json;
  SettingsResult result;
  bool written = false;
  {
    std::lock_guard lock(guard);
    result = read_settings(call.body, call.length, *known.panel, kFeatures, choices);
    if (result.readable) {
      chosen = true;
      written = write_settings(choices, json);
    }
  }
  if (!result.readable)
    return refuse(call.request);
  post(Request::Settings);
  if (!written)
    return send(call.request, false, json);
  httpd_resp_set_type(call.request, "application/json");
  httpd_resp_set_hdr(call.request, "Cache-Control", "no-store");
  char refused[80];
  snprintf(refused, sizeof(refused), "{\"refused\":\"%s\",\"settings\":", result.first);
  httpd_resp_sendstr_chunk(call.request, refused);
  httpd_resp_sendstr_chunk(call.request, json.data());
  httpd_resp_sendstr_chunk(call.request, "}");
  return httpd_resp_sendstr_chunk(call.request, nullptr);
}

// ---- Photos ----

static esp_err_t get_photo(const Call &call) {
  Buffer<uint8_t> file;
  if (!internal::read_photo(file))
    return send(call.request, "404 Not Found", "{}");
  httpd_resp_set_type(call.request, "application/octet-stream");
  httpd_resp_set_hdr(call.request, "Cache-Control", "no-store");
  return httpd_resp_send(call.request, reinterpret_cast<const char *>(file.data()), file.size());
}

static esp_err_t redraw(const Call &call) {
  redraw_asked = true;
  post(Request::Redraw);
  return ok(call.request);
}

// The card, as long as the answer lasts. If it cannot be used, the answer has already been sent.
struct CardTurn {
  explicit CardTurn(httpd_req_t *request) : state(card::start(kMostWait)) {
    if (state != card::State::Ready)
      send(request, state == card::State::Busy ? "503 Service Unavailable" : "404 Not Found", "{}");
  }
  ~CardTurn() { card::stop(); }
  const card::State state;
};

static esp_err_t get_folders(const Call &call) {
  constexpr int kMostFolders = 100;
  Buffer<char> json;
  {
    const CardTurn turn(call.request);
    if (turn.state != card::State::Ready)
      return ESP_OK;
    Buffer<FolderName> names;
    const int count = names.resize(kMostFolders) ? list_folders(card::kFolder, names.data(), kMostFolders) : 0;
    if (!write_folders(names.data(), count, json))
      json.resize(0);
  }
  return send(call.request, json.size() > 0, json);
}

// Gives up as soon as the main task wants the card: who pressed the button must not wait for a preview.
class YieldingReader final : public Reader {
public:
  Status open(const char *path) { return file_.open(path); }
  size_t size() const override { return file_.size(); }
  size_t read(uint8_t *to, size_t bytes) override { return gave_up() ? 0 : file_.read(to, bytes); }
  bool seek(size_t position) override { return file_.seek(position); }
  bool failed() const override { return gave_up_ || file_.failed(); }
  bool gave_up() { return gave_up_ = gave_up_ || stopping || card::wanted(); }

private:
  FileReader file_;
  bool gave_up_ = false;
};

// A photo of the card that the settings can change, in small: the page uses it for the preview. First its thumbnail, which
// arrives at once, and then a better copy. Name, date and shape are in the headers.
static esp_err_t send_example(httpd_req_t *request) {
  char query[40] = "", value[4] = "";
  httpd_req_get_url_query_str(request, query, sizeof(query));
  const auto number = [&](const char *name) {
    return httpd_query_key_value(query, name, value, sizeof(value)) == ESP_OK ? atoi(value) : 0;
  };
  const int n = number("n");
  const bool turned = number("turned"), rough = number("rough");
  struct Work {
    Settings settings;
    PhotoPosition from;
    char path[PhotoPosition::kMostPath + 8], found[PhotoPosition::kMostPath];
    PhotoLabel label;
    PhotoInfo info;
    char name[3 * PhotoLabel::kMostName], day[16], id[20], shape[16];
    Buffer<uint8_t> thumbnail;
    SmallCopy copy;
  };
  const std::unique_ptr<Work> w(new (std::nothrow) Work);
  if (!w)
    return send(request, "500 Internal Server Error", "{}");
  {
    std::lock_guard lock(guard);
    w->settings = choices;
    w->from = position;
  }

  const uint32_t from = millis();
  {
    const CardTurn turn(request);
    if (turn.state != card::State::Ready)
      return ESP_OK;
    Library library(library_config(w->settings, *find_panel(PF_PANEL), card::kFolder, kConvertsPhotos ? render_photo : nullptr, kPhotoLimits));
    YieldingReader file;
    const bool found = library.example(w->from, turned, n, w->found, w->label);
    snprintf(w->path, sizeof(w->path), "%s/%s", card::kFolder, w->found);
    if (!found || file.open(w->path) != Status::Ok || !read_info(file, w->info))
      return send(request, file.gave_up() ? "503 Service Unavailable" : "404 Not Found", "{}");
    if (rough)
      read_thumbnail(file, w->thumbnail); // without one the answer is empty
    else if (const Status status = file.seek(0) ? shrink_photo(file, w->copy) : Status::ReadFailed; status != Status::Ok)
      return send(request, file.gave_up() ? "503 Service Unavailable" : "500 Internal Server Error", "{}");
  }
  const uint32_t ready = millis();

  httpd_resp_set_type(request, "image/jpeg");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  char *out = w->name; // only plain characters are allowed in headers
  for (const char *c = w->label.name; *c; c++)
    out += isalnum(uint8_t(*c)) ? (*out = *c, 1) : snprintf(out, 4, "%%%02X", uint8_t(*c));
  *out = 0;
  httpd_resp_set_hdr(request, "X-Photo-Name", w->name);
  const uint64_t id = Library::fingerprint(w->found);
  snprintf(w->id, sizeof(w->id), "%08x%08x", unsigned(id >> 32), unsigned(id));
  httpd_resp_set_hdr(request, "X-Photo-Id", w->id);
  const Date &taken = w->label.taken;
  snprintf(w->day, sizeof(w->day), taken.year ? "%04d-%02d-%02d" : "", taken.year, taken.month, taken.day);
  httpd_resp_set_hdr(request, "X-Photo-Taken", w->day);
  const Size upright = upright_size(w->info.stored, w->info.orientation);
  snprintf(w->shape, sizeof(w->shape), "%dx%d", upright.w, upright.h);
  httpd_resp_set_hdr(request, "X-Photo-Shape", w->shape);
  const uint8_t *data = rough ? w->thumbnail.data() : w->copy.file().data();
  const size_t bytes = rough ? w->thumbnail.size() : w->copy.file().bytes();
  const esp_err_t result = httpd_resp_send(request, reinterpret_cast<const char *>(data), ssize_t(bytes));
  Serial.printf("%s for the phone: %u KB, ready in %u ms, sent in %u ms\n", rough ? "thumbnail" : "small copy", unsigned(bytes / 1024),
                unsigned(ready - from), unsigned(millis() - ready));
  return result;
}

// It may take many seconds, and the other requests must not wait: it has a task of its own, one photo at a time.
static void send_long(void *argument) {
  httpd_req_t *request = static_cast<httpd_req_t *>(argument);
  const int socket = httpd_req_to_sockfd(request);
  const bool complete = send_example(request) == ESP_OK;
  httpd_req_async_handler_complete(request);
  if (complete)
    httpd_queue_work(server, [](void *) {}, nullptr); // the server looks at this connection again
  else
    httpd_sess_trigger_close(server, socket);
  sending = false;
  vTaskDelete(nullptr);
}

static esp_err_t get_example(const Call &call) {
  if (sending.exchange(true))
    return send(call.request, "503 Service Unavailable", "{}");
  httpd_req_t *copy = nullptr;
  if (httpd_req_async_handler_begin(call.request, &copy) == ESP_OK) {
    if (xTaskCreatePinnedToCore(send_long, "photo", 12 * 1024, copy, 3, nullptr, 0) == pdPASS)
      return ESP_OK;
    httpd_req_async_handler_complete(copy);
  }
  sending = false;
  return send(call.request, "500 Internal Server Error", "{}");
}

// ---- Time and WiFi ----

static esp_err_t set_clock(const Call &call) {
  int64_t time = 0;
  if (!read_number(call.body, call.length, "time", time))
    return refuse(call.request);
  if (board_clock::stale()) // otherwise it comes from the internet, or another phone has just told it
    board_clock::set(time);
  return ok(call.request);
}

static esp_err_t get_networks(const Call &call) {
  static FoundNetwork found[radio::kMostFound]; // one request at a time
  const int count = radio::look_around(found, strchr(call.request->uri, '?') != nullptr);
  Buffer<char> json;
  return send(call.request, write_networks(found, count, json), json);
}

// Tries the network that was asked for. If it does not work and the frame was on another one, it goes back there.
static void try_network(void *) {
  JoinRequest request;
  bool setup;
  {
    std::lock_guard lock(guard);
    request = wanted;
    setup = known.mode == WebStatus::Mode::Setup;
  }
  delay(500); // the answer must leave before the radio changes channel
  JoinRequest before;
  const bool was_home = radio::state() == Joining::Joined && !setup && vault::load_home(before);
  const auto join = [](const JoinRequest &network, bool worked_before) {
    radio::join(network, worked_before);
    while (radio::state() == Joining::Trying && !stopping)
      delay(100);
    return radio::state();
  };
  Joining result = join(request, false);
  if (result == Joining::No)
    result = Joining::Failed;
  if (result == Joining::Joined)
    board_clock::ask_internet();
  else if (was_home && !stopping)
    join(before, true);
  {
    std::lock_guard lock(guard);
    outcome = result;
  }
  if (result == Joining::Joined && !setup)
    post(Request::NewHome);
  busy_trying = false;
  vTaskDelete(nullptr);
}

static esp_err_t join_network(const Call &call) {
  JoinRequest request;
  if (!read_join(call.body, call.length, request))
    return refuse(call.request);
  if (busy_trying.exchange(true))
    return send(call.request, "409 Conflict", "{}");
  {
    std::lock_guard lock(guard);
    wanted = request;
    outcome = Joining::Trying;
  }
  if (xTaskCreatePinnedToCore(try_network, "try", 6144, nullptr, 3, nullptr, 0) != pdPASS) {
    busy_trying = false;
    return send(call.request, "500 Internal Server Error", "{}");
  }
  return send(call.request, "202 Accepted", "{}");
}

static esp_err_t get_joining(const Call &call) {
  Buffer<char> json;
  bool written;
  {
    std::lock_guard lock(guard);
    written = write_joining(outcome, wanted.network, json);
  }
  return send(call.request, written, json);
}

static esp_err_t without_home(const Call &call) {
  post(Request::SetupWithout);
  return ok(call.request);
}

static esp_err_t finish_setup(const Call &call) {
  bool with_home = false;
  if (!read_flag(call.body, call.length, "home", with_home))
    return refuse(call.request);
  bool possible;
  {
    std::lock_guard lock(guard);
    possible = known.mode == WebStatus::Mode::Setup && !busy_trying && (!with_home || outcome == Joining::Joined);
  }
  if (!possible)
    return send(call.request, "409 Conflict", "{}");
  post(with_home ? Request::SetupHome : Request::SetupWithout);
  return ok(call.request);
}

static esp_err_t done(const Call &call) {
  post(Request::Done);
  return ok(call.request);
}

struct Route {
  httpd_method_t method;
  const char *path; // after /api/v1/
  bool open;        // also for those who have not entered the code
  esp_err_t (*answer)(const Call &);
};
static constexpr Route kRoutes[] = {
    {HTTP_GET, "status", true, get_status},         {HTTP_POST, "login", true, login},
    {HTTP_PATCH, "settings", false, change_settings}, {HTTP_POST, "clock", false, set_clock},
    {HTTP_GET, "networks", false, get_networks},    {HTTP_GET, "wifi", false, get_joining},
    {HTTP_POST, "wifi", false, join_network},       {HTTP_POST, "wifi/without", false, without_home},
    {HTTP_POST, "setup", false, finish_setup},      {HTTP_POST, "done", false, done},
    {HTTP_GET, "photo", false, get_photo},          {HTTP_POST, "photo/redraw", false, redraw},
    {HTTP_GET, "photos/example", false, get_example}, {HTTP_GET, "folders", false, get_folders},
};

static esp_err_t serve(httpd_req_t *request) {
  constexpr char kApi[] = "/api/v1/";
  if (!asked_to_us(request)) {
    // A phone on the network of the frame looks for the internet: this makes it open the page.
    char ip[16] = "", to[40];
    if (!from_own_network(request))
      radio::address(ip);
    snprintf(to, sizeof(to), "http://%s/", *ip ? ip : radio::kOwnAddress);
    httpd_resp_set_status(request, "302 Found");
    httpd_resp_set_hdr(request, "Location", to);
    httpd_resp_set_hdr(request, "Cache-Control", "no-store");
    return httpd_resp_send(request, nullptr, 0);
  }
  if (strncmp(request->uri, kApi, sizeof(kApi) - 1))
    return request->method == HTTP_GET ? send_page(request) : refuse(request);

  const char *path = request->uri + sizeof(kApi) - 1;
  const size_t length = strcspn(path, "?");
  for (const Route &route : kRoutes) {
    if (route.method != request->method || strlen(route.path) != length || strncmp(route.path, path, length))
      continue;
    Call call = {request, "", 0, from_own_network(request) || has_session(request)};
    if (!call.trusted && !route.open)
      return send(request, "401 Unauthorized", "{}");
    // Other sites cannot add this header: a page open on the phone cannot command the frame.
    char from_page[8] = "";
    httpd_req_get_hdr_value_str(request, "X-Photo-Frame", from_page, sizeof(from_page));
    if (route.method != HTTP_GET && !*from_page)
      return refuse(request);
    if (call.trusted && !strcmp(from_page, "1"))
      was_touched = true;

    static char body[kMostBody + 1]; // one request at a time
    if (request->content_len > kMostBody)
      return send(request, "413 Content Too Large", "{}");
    while (call.length < request->content_len) {
      const int read = httpd_req_recv(request, body + call.length, request->content_len - call.length);
      if (read <= 0)
        return ESP_FAIL;
      call.length += size_t(read);
    }
    body[call.length] = 0;
    call.body = body;
    return route.answer(call);
  }
  return send(request, "404 Not Found", "{}");
}

// ---- For the main task ----

void start() {
  if (server)
    return;
  stopping = false;
  if (!requests) {
    requests = xQueueCreate(8, sizeof(Request));
    Access::Sessions sessions;
    vault::load_sessions(sessions);
    access.restore(sessions);
  }
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.core_id = 0; // photos are converted on the other one
  config.stack_size = 12 * 1024; // folders inside folders
  config.lru_purge_enable = true; // phones keep connections open
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.max_uri_handlers = 3;
  if (httpd_start(&server, &config) != ESP_OK) {
    server = nullptr;
    Serial.println("the web server did NOT start");
    return;
  }
  for (const httpd_method_t method : {HTTP_GET, HTTP_POST, HTTP_PATCH}) {
    const httpd_uri_t all = {.uri = "/*", .method = method, .handler = serve, .user_ctx = nullptr, .is_websocket = false,
                             .handle_ws_control_frames = false, .supported_subprotocol = nullptr};
    httpd_register_uri_handler(server, &all);
  }
}

void stop() {
  stopping = true;
  while (sending)
    delay(20);
  if (server)
    httpd_stop(server);
  server = nullptr;
  while (busy_trying) // otherwise it would use the radio after it was turned off
    delay(20);
}

bool next(Request &request) { return requests && xQueueReceive(requests, &request, 0); }

Settings settings() {
  std::lock_guard lock(guard);
  chosen = false;
  return choices;
}

JoinRequest home() {
  std::lock_guard lock(guard);
  return wanted;
}

void publish(const WebStatus &status, const Settings &settings, const PhotoPosition &reached) {
  std::lock_guard lock(guard);
  known = status;
  position = reached;
  if (!requests || !uxQueueMessagesWaiting(requests))
    redraw_asked = false; // the main task knows about it
  if (!chosen)
    choices = settings;
}

bool touched() { return was_touched.exchange(false); }
bool trying() { return busy_trying; }

void new_code() {
  std::lock_guard lock(guard);
  access.new_code(esp_random());
}

void use_code(const char *code) {
  std::lock_guard lock(guard);
  access.use_code(code);
}

void code(char (&text)[Access::kCodeSize]) {
  std::lock_guard lock(guard);
  strlcpy(text, access.code(), sizeof(text));
}

} // namespace web
