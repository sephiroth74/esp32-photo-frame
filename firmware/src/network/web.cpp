#include "network/web.h"
#include "board/clock.h"
#include "board/features.h"
#include "board/photo.h"
#include "board/rest.h"
#include "build.h"
#include "hardware.h"
#include "network/drive.h"
#include "network/https.h"
#include "network/weather.h"
#include "network/radio.h"
#include "page.h"
#include "storage/internal.h"
#include "storage/store.h"
#include "storage/vault.h"
#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_random.h>
#include <lwip/sockets.h>
#include <memory>
#include <mutex>
#include <new>

using namespace pf;

namespace web {

constexpr size_t kMostBody = 4096;
constexpr uint32_t kMostWait = 1500;       // for the card, while the other task is converting a photo
constexpr uint32_t kMostSaving = 90 * 1000; // the same, when a new photo has already arrived
constexpr size_t kMostUpload = 4 * 1024 * 1024; // the page makes photos smaller before sending them

static httpd_handle_t server = nullptr;
static QueueHandle_t requests = nullptr;
static std::atomic<bool> was_touched{false}, busy_trying{false}, change_asked{false}, check_asked{false}, working{false}, stopping{false};

// Used by both tasks. Never held while sending: a phone that has gone away would stop the frame for seconds.
static std::mutex guard;
static WebStatus known;
static Settings choices;
static PhotoPosition position; // of the photo on the display
static bool chosen = false; // choices has values that the main task has not taken yet
static Access access;
static char chosen_path[PhotoPosition::kMostPath] = ""; // with Request::Show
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

static esp_err_t send_icon(httpd_req_t *request, const uint8_t *image, size_t bytes) {
  httpd_resp_set_type(request, "image/png");
  httpd_resp_set_hdr(request, "Cache-Control", "max-age=604800");
  return httpd_resp_send(request, reinterpret_cast<const char *>(image), ssize_t(bytes));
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
  const DriveLink drive = drive::link();
  {
    std::lock_guard lock(guard);
    WebStatus status = known;
    status.drive = drive;
    status.refreshing |= change_asked;
    status.drive_checking |= check_asked;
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
  const uint32_t from = millis();
  const esp_err_t result = httpd_resp_send(call.request, reinterpret_cast<const char *>(file.data()), file.size());
  Serial.printf("picture for the phone: %u KB, %s in %u ms\n", unsigned(file.size() / 1024), result == ESP_OK ? "sent" : "NOT sent", unsigned(millis() - from));
  return result;
}

// The display changes: until the main task knows, the page must already see it.
static esp_err_t change_photo(const Call &call, Request request) {
  change_asked = true;
  post(request);
  return ok(call.request);
}
static esp_err_t redraw(const Call &call) { return change_photo(call, Request::Redraw); }
static esp_err_t show_next(const Call &call) { return change_photo(call, Request::Next); }
static esp_err_t show_chosen(const Call &call) {
  char path[PhotoPosition::kMostPath];
  if (!read_text(call.body, call.length, "path", path, sizeof(path)) || !Library::valid(path))
    return refuse(call.request);
  {
    std::lock_guard lock(guard);
    strlcpy(chosen_path, path, sizeof(chosen_path));
  }
  return change_photo(call, Request::Show);
}

// ---- Photos ----
//
// On the card or in the internal memory, as the settings say. Answers may take seconds, and the other requests must not wait: a
// task of their own takes them one at a time. Starting the card is slow too, so it stays on while other requests follow.

struct Job {
  httpd_req_t *request;
  esp_err_t (*answer)(httpd_req_t *);
};
static QueueHandle_t jobs = nullptr;
static std::atomic<int> hurried{0}; // those in the queue that someone is waiting for: all but the examples for the preview

static const char *kBusy = "503 Service Unavailable";
static const char *kNotHere = "409 Conflict"; // the frame can only read what is on Google Drive

static bool use_photos(httpd_req_t *request, Source source, uint32_t longest_ms = kMostWait) {
  const card::State state = store::start(source, longest_ms);
  if (state != card::State::Ready)
    send(request, state == card::State::Busy ? kBusy : "404 Not Found", "{}");
  return state == card::State::Ready;
}

// The values after the question mark. Empty if they are missing.
struct Query {
  explicit Query(httpd_req_t *request) { httpd_req_get_url_query_str(request, text, sizeof(text)); }
  // With %20 and the like, as browsers write them.
  void read(const char *name, char *value, size_t size) const {
    if (httpd_query_key_value(text, name, value, size) != ESP_OK)
      *value = 0;
    char *to = value;
    for (const char *from = value; *from; from++) {
      const char digits[3] = {from[0] == '%' ? from[1] : char(0), from[0] == '%' && from[1] ? from[2] : char(0), 0};
      const bool coded = isxdigit(uint8_t(digits[0])) && isxdigit(uint8_t(digits[1]));
      *to++ = coded ? char(strtol(digits, nullptr, 16)) : *from;
      from += coded ? 2 : 0;
    }
    *to = 0;
  }
  int number(const char *name) const {
    char value[8];
    read(name, value, sizeof(value));
    return atoi(value);
  }
  char text[CONFIG_HTTPD_MAX_URI_LEN + 1] = "";
};

// Headers only accept plain characters.
static void encode(const char *from, char *to) { // three times as long
  for (; *from; from++)
    to += isalnum(uint8_t(*from)) ? (*to = *from, 1) : snprintf(to, 4, "%%%02X", uint8_t(*from));
  *to = 0;
}

// settings must stay where it is as long as the library is used.
static Library library_for(const Settings &settings) { return store::library(settings, kConvertsPhotos ? render_photo : nullptr); }
static Settings current_settings() {
  std::lock_guard lock(guard);
  return choices;
}

// The whole body. false if it is too long or the phone has gone away: then the connection has to be closed.
static bool receive(httpd_req_t *request, size_t most, Buffer<uint8_t> &body) {
  if (request->content_len > most || !body.resize(request->content_len + 1)) { // also a zero at the end
    send(request, "413 Content Too Large", "{}");
    return false;
  }
  const uint32_t from = millis();
  for (size_t done = 0, silent = 0; done < request->content_len;) {
    const int count = httpd_req_recv(request, reinterpret_cast<char *>(body.data()) + done, request->content_len - done);
    if (count == HTTPD_SOCK_ERR_TIMEOUT && ++silent < 3 && !stopping)
      continue;
    if (count <= 0) {
      Serial.printf("the phone stopped after %u KB of %u, in %u ms: %d\n", unsigned(done / 1024), unsigned(request->content_len / 1024),
                    unsigned(millis() - from), count);
      return false;
    }
    done += size_t(count), silent = 0;
  }
  return true;
}

static esp_err_t send_folders(httpd_req_t *request) {
  constexpr int kMostFolders = 100;
  if (!use_photos(request, Source::Card)) // there are none in the internal memory
    return ESP_OK;
  Buffer<char> json;
  Buffer<FolderName> names;
  const int count = names.resize(kMostFolders) ? list_folders(card::kFolder, names.data(), kMostFolders) : 0;
  return send(request, write_folders(names.data(), count, json), json);
}

static esp_err_t send_list(httpd_req_t *request) {
  const Settings settings = current_settings();
  if (!use_photos(request, settings.source))
    return ESP_OK;
  const uint32_t from = millis();
  PhotoListWriter list;
  const bool read = library_for(settings).list(&list, PhotoListWriter::add);
  store::stop(); // the answer is long
  if (!read || !list.finish())
    return send(request, read ? "500 Internal Server Error" : "404 Not Found", "{}");
  const uint32_t ready = millis();
  httpd_resp_set_type(request, "application/json");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  const esp_err_t result = httpd_resp_send(request, list.text(), ssize_t(list.length()));
  Serial.printf("list for the phone: %u KB, ready in %u ms, sent in %u ms\n", unsigned(list.length() / 1024), unsigned(ready - from),
                unsigned(millis() - ready));
  return result;
}

// Gives up as soon as the main task wants the photos: who pressed the button must not wait for a preview.
class YieldingReader final : public Reader {
public:
  Status open(const char *path) { return file_.open(path); }
  size_t size() const override { return file_.size(); }
  size_t read(uint8_t *to, size_t bytes) override { return gave_up() ? 0 : file_.read(to, bytes); }
  bool seek(size_t position) override { return file_.seek(position); }
  bool failed() const override { return gave_up_ || file_.failed(); }
  bool gave_up() { return gave_up_ = gave_up_ || stopping || store::wanted() || (humble && hurried > 0); }

  bool humble = false; // it gives up for the other requests too

private:
  FileReader file_;
  bool gave_up_ = false;
};

// Everything a picture for the page needs, too large for the stack.
struct Picture {
  explicit Picture(int shortest) : copy(shortest) {}
  Settings settings;
  PhotoPosition from;
  char path[PhotoPosition::kMostPath] = "", full[PhotoPosition::kMostPath + 20];
  PhotoLabel label;
  PhotoInfo info;
  char name[3 * PhotoLabel::kMostName], day[16], id[20], shape[16];
  char where[3 * PhotoPosition::kMostPath];
  Buffer<char> own, own_header;
  PfrHeader header;
  PfrDetails details;
  YieldingReader file;
  Buffer<uint8_t> bytes; // the thumbnail inside the photo, or a .pfr1 file
  SmallCopy copy;        // or one made now
  JpegWriter converted;

  const uint8_t *data() const { return bytes.size() ? bytes.data() : converted.bytes() ? converted.data() : copy.file().data(); }
  size_t size() const { return bytes.size() ? bytes.size() : converted.bytes() ? converted.bytes() : copy.file().bytes(); }

  Status open() {
    snprintf(full, sizeof(full), "%s/%s", store::folder(settings.source), path);
    return file.open(full);
  }
  // Which photo it is, for those who do not know it.
  void describe(httpd_req_t *request, bool with_shape) {
    encode(label.name, name);
    httpd_resp_set_hdr(request, "X-Photo-Name", name);
    const uint64_t number = Library::fingerprint(path);
    snprintf(id, sizeof(id), "%08x%08x", unsigned(number >> 32), unsigned(number));
    httpd_resp_set_hdr(request, "X-Photo-Id", id);
    snprintf(day, sizeof(day), label.taken.year ? "%04d-%02d-%02d" : "", label.taken.year, label.taken.month, label.taken.day);
    httpd_resp_set_hdr(request, "X-Photo-Taken", day);
    static constexpr const char *kDrawn[] = {"", "date", "name", "date,name"};
    httpd_resp_set_hdr(request, "X-Photo-Drawn", kDrawn[label.drawn & 3]);
    if (!with_shape)
      return;
    const Size upright = upright_size(info.stored, info.orientation);
    snprintf(shape, sizeof(shape), "%dx%d", upright.w, upright.h);
    httpd_resp_set_hdr(request, "X-Photo-Shape", shape);
  }
  esp_err_t send(httpd_req_t *request, const char *what, uint32_t since) {
    const uint32_t ready = millis();
    const esp_err_t result = httpd_resp_send(request, reinterpret_cast<const char *>(data()), ssize_t(size()));
    Serial.printf("%s for the phone: %u KB, ready in %u ms, sent in %u ms\n", what, unsigned(size() / 1024), unsigned(ready - since),
                  unsigned(millis() - ready));
    return result;
  }
  // Without enough memory it is only a matter of waiting: the other task is using it.
  esp_err_t fail(httpd_req_t *request, Status status) {
    const bool later = file.gave_up() || status == Status::OutOfMemory;
    if (!file.gave_up() && status != Status::ReadFailed) // otherwise it was not there, or someone else came first
      Serial.printf("picture for the phone NOT sent: %s\n", to_string(status));
    return web::send(request, later ? kBusy : (status == Status::ReadFailed ? "404 Not Found" : "415 Unsupported Media Type"), "{}");
  }
};
using PicturePointer = std::unique_ptr<Picture>;

// A photo of the card that the settings can change, in small: the page uses it for the preview. First its thumbnail, which
// arrives at once, and then a better copy. Name, date and shape are in the headers.
static esp_err_t send_example(httpd_req_t *request) {
  const Query query(request);
  const bool rough = query.number("rough");
  const PicturePointer p(new (std::nothrow) Picture(kPreviewSide));
  if (!p)
    return send(request, kBusy, "{}");
  {
    std::lock_guard lock(guard);
    p->settings = choices;
    p->from = position;
  }
  if (!use_photos(request, p->settings.source))
    return ESP_OK;
  const uint32_t from = millis();
  p->file.humble = !rough; // it can take ten seconds
  Library library = library_for(p->settings);
  if (!library.example(p->from, query.number("turned"), query.number("n"), p->path, p->label) || p->open() != Status::Ok ||
      !read_info(p->file, p->info))
    return p->fail(request, Status::ReadFailed);
  if (rough)
    read_thumbnail(p->file, p->bytes); // without one the answer is empty
  else if (const Status status = p->file.seek(0) ? shrink_photo(p->file, p->copy) : Status::ReadFailed; status != Status::Ok)
    return p->fail(request, status);
  if (write_own(library.own(p->path), p->own) && p->own_header.resize(3 * p->own.size())) {
    encode(p->own.data(), p->own_header.data());
    httpd_resp_set_hdr(request, "X-Photo-Own", p->own_header.data());
  }
  encode(p->path, p->where);
  httpd_resp_set_hdr(request, "X-Photo-Path", p->where);
  httpd_resp_set_type(request, "image/jpeg");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  p->describe(request, true);
  return p->send(request, rough ? "thumbnail" : "small copy", from);
}

// One photo of the list. Large: as it is for the preview, or a whole .pfr1 file. The browser keeps them: the address changes
// together with the file.
static esp_err_t send_picture(httpd_req_t *request, bool large) {
  const Query query(request);
  const PicturePointer p(new (std::nothrow) Picture(large ? kPreviewSide : kThumbnailSide));
  if (!p)
    return send(request, kBusy, "{}");
  query.read("path", p->path, sizeof(p->path));
  if (!Library::valid(p->path))
    return refuse(request);
  p->settings = current_settings();
  if (!use_photos(request, p->settings.source))
    return ESP_OK;
  const uint32_t from = millis();
  const Panel &panel = *find_panel(PF_PANEL);
  const bool converted = Library::prepared(p->path);
  Status status = p->open();
  if (status != Status::Ok)
    return p->fail(request, status);
  if (converted) {
    Frame frame;
    status = pfr_read_info(p->file, p->header, p->details);
    p->label = labels_of(p->header, p->details, p->path).first;
    if (status == Status::Ok && (large || !pfr_read_thumbnail(p->file, p->header, p->bytes)))
      status = p->file.seek(0) ? pfr_load(p->file, panel, 0, frame) : Status::ReadFailed;
    if (status == Status::Ok && large) // also version 1, which is twice as long
      status = pfr_encode(frame, pfr_header_for(frame, p->header.rotation), p->bytes) ? Status::Ok : Status::OutOfMemory;
    else if (status == Status::Ok && !p->bytes.size())
      status = shrink_frame(frame, p->header.rotation, panel, p->converted);
  } else {
    status = read_info(p->file, p->info) ? Status::Ok : Status::BadPhoto;
    p->label = label_for(p->path, p->info.taken);
    if (status == Status::Ok && (large || !read_thumbnail(p->file, p->bytes)))
      status = p->file.seek(0) ? shrink_photo(p->file, p->copy) : Status::ReadFailed;
  }
  if (status != Status::Ok)
    return p->fail(request, status);
  httpd_resp_set_type(request, converted && large ? "application/octet-stream" : "image/jpeg");
  httpd_resp_set_hdr(request, "Cache-Control", "private, max-age=31536000, immutable");
  p->describe(request, !converted);
  if (large)
    store::stop(); // the answer is long
  return p->send(request, large ? "photo" : "thumbnail", from);
}
static esp_err_t send_thumbnail(httpd_req_t *request) { return send_picture(request, false); }
static esp_err_t send_view(httpd_req_t *request) { return send_picture(request, true); }

static PhotoPaths displayed() {
  std::lock_guard lock(guard);
  return known.paths;
}

static esp_err_t add_photo(httpd_req_t *request) {
  const Query query(request);
  char name[300], adjusted[300], path[PhotoPosition::kMostPath];
  query.read("name", name, sizeof(name));
  query.read("own", adjusted, sizeof(adjusted)); // together with the photo: it may go to the display at once
  Buffer<uint8_t> photo;
  const uint32_t from = millis();
  store::stop(); // it may take a while to arrive
  Serial.printf("photo from the phone: %u KB on their way\n", unsigned(request->content_len / 1024));
  if (!receive(request, kMostUpload, photo))
    return ESP_FAIL;
  const uint32_t arrived = millis();
  const Settings settings = current_settings();
  if (settings.source == Source::Drive)
    return send(request, kNotHere, "{}");
  PhotoOwn own;
  if (*adjusted && !read_own(adjusted, strlen(adjusted), own).ok)
    return refuse(request);
  if (!use_photos(request, settings.source, kMostSaving))
    return ESP_OK;
  Library library = library_for(settings);
  if (!store::fits(settings.source, photo.size())) // there are some that were sent but never shown
    library.erase_others(displayed());
  const bool fits = store::fits(settings.source, photo.size());
  const Status status = fits ? library.add(name, photo.data(), photo.size() - 1, path) : Status::WriteFailed;
  Serial.printf("photo from the phone: %u KB, %s, arrived in %u ms, written in %u ms\n", unsigned(photo.size() / 1024), to_string(status),
                unsigned(arrived - from), unsigned(millis() - arrived));
  if (status != Status::Ok)
    return send(request, status == Status::WriteFailed ? "507 Insufficient Storage" : "415 Unsupported Media Type", "{}");
  if (*adjusted) { // the same photo may have already been there
    if (store::on_card(settings.source)) {
      const PhotoOwn before = library.own(path);
      strlcpy(own.with, before.with, sizeof(own.with));
      own.second = before.second;
    }
    if (!(own == library.own(path)) && !library.set_own(path, own))
      return send(request, "507 Insufficient Storage", "{}");
  }
  post(Request::Added);
  Buffer<char> json;
  return send(request, write_text("path", path, json), json);
}

static esp_err_t erase_photos(httpd_req_t *request) {
  Buffer<uint8_t> body;
  if (!receive(request, 4 * kMostBody, body))
    return ESP_FAIL;
  const Settings settings = current_settings();
  if (settings.source == Source::Drive)
    return send(request, kNotHere, "{}");
  if (!use_photos(request, settings.source))
    return ESP_OK;
  struct Work {
    Library library;
    int failed = 0;
  } work = {library_for(settings)};
  const bool read = read_paths(reinterpret_cast<const char *>(body.data()), body.size() - 1, &work, [](void *to, const char *path) {
    Work &work = *static_cast<Work *>(to);
    work.failed += !work.library.erase(path);
  });
  if (!read)
    return refuse(request);
  post(Request::Changed);
  char json[32];
  snprintf(json, sizeof(json), "{\"failed\":%d}", work.failed);
  return send(request, "200 OK", json);
}

static bool on_display(const char *path) {
  const PhotoPaths paths = displayed();
  return *path && (!strcmp(path, paths.first) || !strcmp(path, paths.second));
}

// From now on two photos share the screen. With only one path, that photo is on its own again: if they are on the display, they
// stay there until the next change.
static esp_err_t join_photos(httpd_req_t *request) {
  Buffer<uint8_t> body;
  if (!receive(request, kMostBody, body))
    return ESP_FAIL;
  struct Two {
    PhotoPaths paths;
    int count = 0;
  };
  const std::unique_ptr<Two> two(new (std::nothrow) Two);
  const bool read = two && read_paths(reinterpret_cast<const char *>(body.data()), body.size() - 1, two.get(), [](void *to, const char *path) {
    Two &two = *static_cast<Two *>(to);
    if (two.count < 2)
      strlcpy(two.count ? two.paths.second : two.paths.first, path, sizeof(two.paths.first));
    two.count++;
  });
  if (!read || two->count < 1 || two->count > 2)
    return refuse(request);
  const Settings settings = current_settings();
  if (!use_photos(request, settings.source, kMostSaving))
    return ESP_OK;
  const Status status = library_for(settings).join(two->paths.first, two->paths.second);
  if (status == Status::Ok && two->count == 2 && (on_display(two->paths.first) || on_display(two->paths.second))) {
    internal::forget_look();
    post(Request::Changed);
  }
  return send(request, status == Status::Ok ? "200 OK" : status == Status::BadArgument ? "409 Conflict" : "507 Insufficient Storage", "{}");
}

// How large some photos are. The frame has to open them, so the page asks for a few at a time.
static esp_err_t send_sizes(httpd_req_t *request) {
  constexpr int kMostPhotos = 50;
  Buffer<uint8_t> body;
  if (!receive(request, 4 * kMostBody, body))
    return ESP_FAIL;
  const Settings settings = current_settings();
  if (!use_photos(request, settings.source))
    return ESP_OK;
  const uint32_t from = millis();
  struct Work {
    Library library;
    Size sizes[kMostPhotos];
    int count = 0;
  };
  const std::unique_ptr<Work> work(new (std::nothrow) Work{library_for(settings)});
  const bool read = work && read_paths(reinterpret_cast<const char *>(body.data()), body.size() - 1, work.get(), [](void *to, const char *path) {
    Work &work = *static_cast<Work *>(to);
    if (work.count == kMostPhotos || stopping || store::wanted() || (work.count && hurried > 0))
      return;
    Size &size = work.sizes[work.count++];
    if (!work.library.size_of(path, size))
      size = {};
  });
  if (!read)
    return refuse(request);
  Serial.printf("sizes of %d photos for the phone, %u ms\n", work->count, unsigned(millis() - from));
  Buffer<char> json;
  return send(request, write_sizes(work->sizes, work->count, json), json); // fewer than asked if someone needs the photos
}

// How one photo was adjusted. With a body, it changes.
static esp_err_t adjust_photo(httpd_req_t *request) {
  const Query query(request);
  char path[PhotoPosition::kMostPath];
  query.read("path", path, sizeof(path));
  Buffer<uint8_t> body;
  if (!receive(request, kMostBody, body))
    return ESP_FAIL;
  if (!Library::valid(path))
    return refuse(request);
  const Settings settings = current_settings();
  if (!use_photos(request, settings.source, request->method == HTTP_GET ? kMostWait : kMostSaving))
    return ESP_OK;
  const Library library = library_for(settings);
  PhotoOwn own = library.own(path);
  if (request->method != HTTP_GET) {
    if (!read_own(reinterpret_cast<const char *>(body.data()), body.size() - 1, own).ok)
      return refuse(request);
    if (!library.set_own(path, own))
      return send(request, "507 Insufficient Storage", "{}");
    if (on_display(path)) {
      internal::forget_look();
      post(Request::Changed);
    }
  }
  Buffer<char> json;
  return send(request, write_own(own, json), json);
}

// For whoever assists with the frame. The card is only described if nobody else is using it.
static esp_err_t send_details(httpd_req_t *request) {
  WebDetails d;
  const auto kilobytes = [](size_t bytes) { return uint32_t(bytes / 1024); };
  const uint64_t mac = ESP.getEfuseMac();
  const uint8_t *byte = reinterpret_cast<const uint8_t *>(&mac);
  snprintf(d.id, sizeof(d.id), "%02x:%02x:%02x:%02x:%02x:%02x", byte[0], byte[1], byte[2], byte[3], byte[4], byte[5]);
  d.board = HARDWARE_NAME, d.chip = ESP.getChipModel(), d.revision = ESP.getChipRevision();
  d.cores = ESP.getChipCores(), d.mhz = int(ESP.getCpuFreqMHz()), d.celsius = int(lroundf(temperatureRead()));
  d.ram = kilobytes(ESP.getHeapSize()), d.ram_free = kilobytes(ESP.getFreeHeap()), d.ram_least = kilobytes(ESP.getMinFreeHeap());
  d.psram = kilobytes(ESP.getPsramSize()), d.psram_free = kilobytes(ESP.getFreePsram()), d.flash = kilobytes(ESP.getFlashChipSize());
  d.version = kVersion, d.build = kBuild, d.system = ESP.getSdkVersion(), d.language = kLanguage;
  static const uint32_t program = ESP.getSketchSize(); // it reads the whole program
  const esp_partition_t *place = esp_ota_get_running_partition();
  d.program = kilobytes(program), d.program_room = place ? kilobytes(place->size) : 0;
  d.card = store::start(Source::Card, kMostWait) == card::State::Ready;
  if (d.card) {
    const card::Info info = card::info();
    d.card_type = info.type, d.card_format = info.format, d.card_bus = info.sdmmc ? "SDMMC" : "SPI", d.card_khz = info.khz;
    d.card_size = uint64_t(info.megabytes) * 1048576, d.card_free = card::room();
  }
  if (WiFi.isConnected())
    d.dbm = radio::dbm(), d.channel = WiFi.channel(), radio::address(d.address);
  {
    std::lock_guard lock(guard);
    d.millivolts = known.has_battery ? known.millivolts : 0;
  }
  d.running = now(), d.started = rest::why(), d.faults = rest::faults();
  d.by_itself = rest::report().by_itself, d.by_button = rest::report().by_button;
  Buffer<char> json;
  return send(request, write_details(d, json), json);
}

// ---- Google Drive ----
//
// Google may take seconds to answer: the same task does this too. It leaves the photos to the others meanwhile.

static esp_err_t start_drive(const Call &call) {
  char host[64] = "";
  httpd_req_get_hdr_value_str(call.request, "Host", host, sizeof(host));
  if (radio::state() != Joining::Joined) // there is no internet
    return send(call.request, "409 Conflict", "{}");
  Buffer<char> address, json;
  if (!drive::start(host, address))
    return refuse(call.request);
  return send(call.request, write_text("address", address.data(), json), json);
}

// How it goes is in the status: the main task is the one that keeps the list.
static esp_err_t check_drive(const Call &call) {
  if (radio::state() != Joining::Joined || current_settings().source != Source::Drive)
    return send(call.request, "409 Conflict", "{}");
  check_asked = true;
  post(Request::Check);
  return ok(call.request);
}

static esp_err_t tell(httpd_req_t *request, DriveAnswer answer) {
  static constexpr const char *kProblems[] = {"", "sign_in", "permission", "missing", "refused", "unreachable"};
  if (answer == DriveAnswer::Ok)
    return ok(request);
  char json[40];
  snprintf(json, sizeof(json), "{\"problem\":\"%s\"}", kProblems[int(answer)]);
  return send(request, "502 Bad Gateway", json);
}

static esp_err_t finish_drive(httpd_req_t *request) {
  Buffer<uint8_t> body;
  if (!receive(request, kMostBody, body))
    return ESP_FAIL;
  const char *json = reinterpret_cast<const char *>(body.data());
  char state[sizeof(DriveSignIn::state)], code[513];
  if (!read_text(json, body.size() - 1, "state", state, sizeof(state)) || !read_text(json, body.size() - 1, "code", code, sizeof(code)))
    return refuse(request);
  store::stop();
  const DriveAnswer answer = drive::finish(state, code);
  if (answer == DriveAnswer::Ok)
    post(Request::Drive);
  return tell(request, answer);
}

static esp_err_t send_drive_folder(httpd_req_t *request) {
  const Query query(request);
  char folder[kMostDriveId];
  query.read("in", folder, sizeof(folder));
  store::stop();
  Buffer<char> json;
  const DriveAnswer answer = drive::look(*folder ? folder : "root", json);
  return answer == DriveAnswer::Ok ? send(request, true, json) : tell(request, answer);
}

static esp_err_t choose_drive_folder(httpd_req_t *request) {
  Buffer<uint8_t> body;
  if (!receive(request, kMostBody, body))
    return ESP_FAIL;
  const char *json = reinterpret_cast<const char *>(body.data());
  char folder[kMostDriveId], name[kMostDriveName];
  if (!read_text(json, body.size() - 1, "id", folder, sizeof(folder)) || !read_text(json, body.size() - 1, "name", name, sizeof(name)))
    return refuse(request);
  if (!drive::choose(folder, name))
    return refuse(request);
  post(Request::Drive);
  return ok(request);
}

static esp_err_t leave_drive(httpd_req_t *request) {
  store::stop();
  const DriveAnswer answer = drive::sign_out();
  post(Request::Drive);
  return tell(request, answer);
}

// ---- Weather ----

static esp_err_t send_cities(httpd_req_t *request) {
  const Query query(request);
  char name[3 * City::kMostName], language[8]; // percent-encoded
  query.read("name", name, sizeof(name));
  query.read("language", language, sizeof(language));
  if (radio::state() != Joining::Joined) // there is no internet
    return send(request, "409 Conflict", "{}");
  store::stop();
  Buffer<char> json;
  const DriveAnswer answer = weather::find(name, language, json);
  return answer == DriveAnswer::Ok ? send(request, true, json) : tell(request, answer);
}

static void finish(const Job &job, esp_err_t result) {
  const int socket = httpd_req_to_sockfd(job.request);
  httpd_req_async_handler_complete(job.request);
  if (result == ESP_OK)
    httpd_queue_work(server, [](void *) {}, nullptr); // the server looks at this connection again
  else
    httpd_sess_trigger_close(server, socket);
}

static void serve_photos(void *) {
  constexpr int kPatience = 8; // times 50 ms, with the card on
  Job job;
  for (int idle = 0; !stopping;) {
    if (xQueueReceive(jobs, &job, pdMS_TO_TICKS(50))) {
      hurried -= job.answer != send_example;
      finish(job, job.answer(job.request));
      idle = 0;
    }
    if (store::wanted() || ++idle > kPatience)
      store::stop();
    https::rest();
  }
  store::stop();
  https::rest(true);
  while (xQueueReceive(jobs, &job, 0))
    finish(job, ESP_FAIL);
  working = false;
  vTaskDelete(nullptr);
}

static esp_err_t leave_to_photos(httpd_req_t *request, esp_err_t (*answer)(httpd_req_t *)) {
  Job job = {nullptr, answer};
  if (!working || !uxQueueSpacesAvailable(jobs))
    return send(request, kBusy, "{}");
  if (httpd_req_async_handler_begin(request, &job.request) != ESP_OK)
    return send(request, "500 Internal Server Error", "{}");
  hurried += answer != send_example;
  xQueueSend(jobs, &job, 0); // only this task adds to it
  return ESP_OK;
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
  esp_err_t (*photos)(httpd_req_t *) = nullptr; // answered by the other task
};
static constexpr Route kRoutes[] = {
    {HTTP_GET, "status", true, get_status},
    {HTTP_POST, "login", true, login},
    {HTTP_PATCH, "settings", false, change_settings},
    {HTTP_GET, "details", false, nullptr, send_details},
    {HTTP_POST, "clock", false, set_clock},
    {HTTP_GET, "networks", false, get_networks},
    {HTTP_GET, "wifi", false, get_joining},
    {HTTP_POST, "wifi", false, join_network},
    {HTTP_POST, "wifi/without", false, without_home},
    {HTTP_POST, "setup", false, finish_setup},
    {HTTP_POST, "done", false, done},
    {HTTP_GET, "photo", false, get_photo},
    {HTTP_POST, "photo/redraw", false, redraw},
    {HTTP_POST, "photo/next", false, show_next},
    {HTTP_POST, "photo/show", false, show_chosen},
    {HTTP_GET, "folders", false, nullptr, send_folders},
    {HTTP_GET, "photos", false, nullptr, send_list},
    {HTTP_POST, "photos", false, nullptr, add_photo},
    {HTTP_POST, "photos/delete", false, nullptr, erase_photos},
    {HTTP_GET, "photos/thumbnail", false, nullptr, send_thumbnail},
    {HTTP_GET, "photos/view", false, nullptr, send_view},
    {HTTP_GET, "photos/own", false, nullptr, adjust_photo},
    {HTTP_PATCH, "photos/own", false, nullptr, adjust_photo},
    {HTTP_GET, "photos/example", false, nullptr, send_example},
    {HTTP_POST, "photos/together", false, nullptr, join_photos},
    {HTTP_POST, "photos/sizes", false, nullptr, send_sizes},
    {HTTP_POST, "drive/start", false, start_drive},
    {HTTP_POST, "drive/check", false, check_drive},
    {HTTP_POST, "drive/finish", false, nullptr, finish_drive},
    {HTTP_GET, "drive/folders", false, nullptr, send_drive_folder},
    {HTTP_POST, "drive/folder", false, nullptr, choose_drive_folder},
    {HTTP_POST, "drive/out", false, nullptr, leave_drive},
    {HTTP_GET, "weather/cities", false, nullptr, send_cities},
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
  if (!strcmp(request->uri, "/icon.png"))
    return send_icon(request, kIcon, sizeof(kIcon));
  if (!strcmp(request->uri, "/apple-touch-icon.png"))
    return send_icon(request, kTouchIcon, sizeof(kTouchIcon));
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

    if (route.photos)
      return leave_to_photos(request, route.photos);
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
    jobs = xQueueCreate(6, sizeof(Job));
    Access::Sessions sessions;
    vault::load_sessions(sessions);
    access.restore(sessions);
  }
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.core_id = 0; // photos are converted on the other one
  config.stack_size = 8 * 1024;
  config.lru_purge_enable = true; // phones keep connections open
  config.uri_match_fn = httpd_uri_match_wildcard;
  config.max_uri_handlers = 3;
  if (httpd_start(&server, &config) != ESP_OK) {
    server = nullptr;
    Serial.println("the web server did NOT start");
    return;
  }
  working = xTaskCreatePinnedToCore(serve_photos, "photos", 16 * 1024, nullptr, 3, nullptr, 0) == pdPASS; // folders inside folders
  for (const httpd_method_t method : {HTTP_GET, HTTP_POST, HTTP_PATCH}) {
    const httpd_uri_t all = {.uri = "/*", .method = method, .handler = serve, .user_ctx = nullptr, .is_websocket = false,
                             .handle_ws_control_frames = false, .supported_subprotocol = nullptr};
    httpd_register_uri_handler(server, &all);
  }
}

void stop() {
  stopping = true;
  while (working)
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

void chosen_photo(char (&path)[PhotoPosition::kMostPath]) {
  std::lock_guard lock(guard);
  strlcpy(path, chosen_path, sizeof(path));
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
    change_asked = check_asked = false; // the main task knows about it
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
