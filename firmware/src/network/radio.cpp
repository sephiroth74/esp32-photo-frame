#include "network/radio.h"
#include "photoframe/local_name.h"
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <algorithm>
#include <atomic>
#include <esp_mac.h>
#include <esp_wifi.h>
#include <lwip/tcpip.h>
#include <lwip/udp.h>
#include <mutex>

using namespace pf;

namespace radio {

constexpr uint32_t kMostWait = 20000, kFresh = 60000;
constexpr int kMostMissing = 4, kMostRefused = 2, kMostRefusedKnown = 5; // times. Even the right password may be refused once

static std::recursive_mutex busy;
static std::atomic<Joining> joining{Joining::No};
static std::atomic<uint32_t> started{0};
static std::atomic<int> missing{0}, refused{0}, most_refused{kMostRefused};
static std::atomic<bool> own{false};
static bool announced = false; // the name ending with .local
static DNSServer dns;

static FoundNetwork around[kMostFound];
static int around_count = 0, best_channel = 1;
static uint32_t looked_at = 0;

FrameNames names() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  return names_for(mac);
}

static Joining reason() { return refused ? Joining::WrongPassword : (missing ? Joining::TooFar : Joining::Failed); }

static void on_event(arduino_event_id_t event, arduino_event_info_t info) {
  if (event == ARDUINO_EVENT_WIFI_STA_GOT_IP) {
    if (joining == Joining::Trying)
      joining = Joining::Joined;
    return;
  }
  if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED || event == ARDUINO_EVENT_WIFI_AP_STADISCONNECTED) {
    if (event == ARDUINO_EVENT_WIFI_AP_STACONNECTED)
      Serial.println("WiFi: a phone has joined");
    else
      Serial.printf("WiFi: a phone has left, reason %u\n", info.wifi_ap_stadisconnected.reason);
    return;
  }
  if (event != ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
    return;
  const uint8_t why = info.wifi_sta_disconnected.reason;
  Serial.printf("WiFi: disconnected, reason %u\n", why);
  if (joining == Joining::Joined)
    joining = Joining::No;
  if (joining != Joining::Trying || why == WIFI_REASON_ASSOC_LEAVE) // left on purpose
    return;
  if (why == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || why == WIFI_REASON_HANDSHAKE_TIMEOUT || why == WIFI_REASON_AUTH_FAIL ||
      why == WIFI_REASON_MIC_FAILURE)
    refused++;
  else if (why >= WIFI_REASON_NO_AP_FOUND_W_COMPATIBLE_SECURITY || why == WIFI_REASON_NO_AP_FOUND)
    missing++;
  if (refused >= most_refused || missing >= kMostMissing || millis() - started > kMostWait)
    joining = reason();
  else
    esp_wifi_connect();
}

static void begin() {
  static bool ready = false;
  if (ready)
    return;
  ready = true;
  WiFi.persistent(false); // the password is in the vault
  WiFi.setAutoReconnect(false);
  WiFi.setHostname(names().host);
  WiFi.setMinSecurity(WIFI_AUTH_WPA_PSK);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN); // with several access points of the same network, the nearest one
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.onEvent(on_event);
}

static void answer_to_name() {
  const FrameNames mine = names();
  if (announced || !MDNS.begin(mine.host))
    return;
  announced = true;
  MDNS.setInstanceName(mine.network);
  MDNS.addService("http", "tcp", 80);
}

// The library that answers to the name never says that there is no IPv6 address, and computers wait for it. So the questions come
// here first. It runs in the task of the network, which has little stack.
static udp_recv_fn library = nullptr;
constexpr uint16_t kMdnsPort = 5353;

static void hear(void *arg, udp_pcb *pcb, pbuf *packet, const ip_addr_t *from, u16_t port) {
  static const FrameNames mine = names();
  static uint8_t query[512], answer[kMostNoIpv6];
  const bool to_all = port == kMdnsPort;
  const size_t size = packet && IP_IS_V4(from) && packet->tot_len <= sizeof(query) ? pbuf_copy_partial(packet, query, sizeof(query), 0) : 0;
  if (const size_t length = size ? say_no_ipv6(query, size, mine.host, to_all, answer) : 0)
    if (pbuf *out = pbuf_alloc(PBUF_TRANSPORT, u16_t(length), PBUF_RAM)) {
      const ip_addr_t everybody = IPADDR4_INIT_BYTES(224, 0, 0, 251);
      pbuf_take(out, answer, u16_t(length));
      udp_sendto_if(pcb, out, to_all ? &everybody : from, port, ip_current_input_netif());
      pbuf_free(out);
    }
  library(arg, pcb, packet, from, port);
}

static void hear_questions() {
  static std::atomic<uint32_t> looked{0};
  if (!announced || millis() - looked < 1000) // the library starts and stops listening when it wants
    return;
  looked = millis();
  LOCK_TCPIP_CORE();
  for (udp_pcb *pcb = udp_pcbs; pcb; pcb = pcb->next)
    if (pcb->local_port == kMdnsPort && pcb->recv && pcb->recv != hear)
      library = pcb->recv, pcb->recv = hear;
  UNLOCK_TCPIP_CORE();
}

void join(const JoinRequest &network, bool worked_before) {
  std::lock_guard lock(busy);
  begin();
  joining = Joining::No;
  WiFi.mode(own ? WIFI_AP_STA : WIFI_STA);
  if (WiFi.isConnected())
    WiFi.disconnect(false, false, 1000);
  missing = refused = 0;
  most_refused = worked_before ? kMostRefusedKnown : kMostRefused;
  started = millis();
  joining = Joining::Trying;
  WiFi.begin(network.network, *network.password ? network.password : nullptr);
  answer_to_name();
}

Joining state() {
  hear_questions();
  if (joining == Joining::Trying && millis() - started > kMostWait + 5000) {
    joining = reason();
    esp_wifi_disconnect();
  }
  return joining;
}

static void look() {
  constexpr int kLastEverywhere = 11; // some countries do not allow the following channels
  const int count = WiFi.scanNetworks(false, false, false, 120);
  if (count < 0) { // busy joining: the previous list is better than nothing
    Serial.println("WiFi: could NOT look around");
    return;
  }
  around_count = 0;
  for (int i = 0; i < count && around_count < kMostFound; i++) {
    const wifi_auth_mode_t lock = WiFi.encryptionType(i);
    if (lock == WIFI_AUTH_WPA2_ENTERPRISE || lock == WIFI_AUTH_WPA3_ENTERPRISE || lock == WIFI_AUTH_WPA2_WPA3_ENTERPRISE)
      continue; // they want a user name too
    if (around_count == 0)
      best_channel = std::min(int(WiFi.channel(i)), kLastEverywhere); // they are sorted by signal
    FoundNetwork &found = around[around_count++];
    strlcpy(found.name, WiFi.SSID(i).c_str(), sizeof(found.name));
    found.dbm = int8_t(WiFi.RSSI(i));
    found.open = lock == WIFI_AUTH_OPEN;
  }
  WiFi.scanDelete();
  around_count = tidy_networks(around, around_count);
  looked_at = millis();
  Serial.printf("WiFi: %d networks around, best channel %d\n", around_count, best_channel);
}

int look_around(FoundNetwork (&found)[kMostFound], bool again) {
  std::lock_guard lock(busy);
  begin();
  if (again || !looked_at || millis() - looked_at > kFresh) {
    WiFi.mode(own ? WIFI_AP_STA : WIFI_STA);
    look();
  }
  memcpy(found, around, sizeof(around));
  return around_count;
}

void create(const char *password) {
  std::lock_guard lock(busy);
  begin();
  if (own)
    return;
  WiFi.mode(WIFI_AP_STA);
  const FrameNames mine = names();
  IPAddress address;
  address.fromString(kOwnAddress);
  WiFi.softAPConfig(address, address, IPAddress(255, 255, 255, 0));
  own = WiFi.softAP(mine.network, password, best_channel);
  dns.setTTL(60);
  dns.start(53, "*", WiFi.softAPIP());
  answer_to_name();
  Serial.printf("WiFi: network %s %s\n", mine.network, own ? "created" : "NOT created");
}

bool created() { return own; }
int phones() { return own ? WiFi.softAPgetStationNum() : 0; }

void leave_home() {
  std::lock_guard lock(busy);
  joining = Joining::No;
  WiFi.disconnect(false, false, 500);
}

void close_created() {
  std::lock_guard lock(busy);
  if (!own)
    return;
  own = false;
  dns.stop();
  WiFi.softAPdisconnect(false);
  WiFi.mode(WIFI_STA);
  Serial.println("WiFi: own network closed");
}

void stop() {
  std::lock_guard lock(busy);
  if (WiFi.getMode() == WIFI_OFF)
    return;
  joining = Joining::No;
  close_created();
  if (announced)
    MDNS.end();
  announced = false;
  WiFi.disconnect(false, false, 500);
  WiFi.mode(WIFI_OFF);
  Serial.println("WiFi: off");
}

void stay_awake(bool awake) {
  static std::atomic<bool> was{false}; // as Arduino starts
  if (was == awake) // without waiting for who is looking around
    return;
  std::lock_guard lock(busy);
  was = awake;
  WiFi.setSleep(!awake); // also for the next time that it is turned on
}

int dbm() { return WiFi.isConnected() ? WiFi.RSSI() : -100; }
uint32_t address_number() { return joining == Joining::Joined ? uint32_t(WiFi.localIP()) : 0; }
void address(char (&text)[16]) { strlcpy(text, address_number() ? WiFi.localIP().toString().c_str() : "", sizeof(text)); }

} // namespace radio
