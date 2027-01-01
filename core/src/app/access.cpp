#include "photoframe/access.h"
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace pf {

static constexpr char kDomain[] = ".local";

FrameNames names_for(const uint8_t mac[6]) {
  FrameNames names;
  std::snprintf(names.network, sizeof(names.network), "PhotoFrame-%02X", mac[5]);
  std::snprintf(names.host, sizeof(names.host), "photoframe-%02x", mac[5]);
  std::snprintf(names.address, sizeof(names.address), "%s%s", names.host, kDomain);
  return names;
}

void make_password(const uint8_t random[8], char (&password)[kPasswordSize]) {
  static constexpr char kClear[] = "abcdefghjkmnpqrstuvwxyz23456789x"; // 32: no i, l, o, 0 and 1
  static_assert(sizeof(kClear) == 33);
  for (int i = 0, at = 0; i < 8; i++) {
    if (i == 4)
      password[at++] = '-';
    password[at++] = kClear[random[i] % 32];
  }
  password[kPasswordSize - 1] = 0;
}

static bool same_word(const char *a, const char *b, size_t length) {
  const auto small = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
  for (size_t i = 0; i < length; i++)
    if (small(a[i]) != small(b[i]))
      return false;
  return true;
}

bool is_our_host(const char *host, const FrameNames &names, const char *ip) {
  const char *colon = std::strchr(host, ':');
  const size_t length = colon ? size_t(colon - host) : std::strlen(host);
  for (const char *ours : {static_cast<const char *>(names.host), static_cast<const char *>(names.address), ip})
    if (length && std::strlen(ours) == length && same_word(host, ours, length))
      return true;
  return false;
}

void Access::new_code(uint32_t random) { std::snprintf(code_, sizeof(code_), "%06u", unsigned(random % 1000000)); }

void Access::use_code(const char *code) { std::snprintf(code_, sizeof(code_), "%s", code); }

// Takes the same time for every wrong text.
static bool same_secret(const char *a, const char *b, size_t length) {
  uint8_t different = 0;
  for (size_t i = 0; i < length; i++)
    different |= uint8_t(a[i] ^ b[i]);
  return different == 0;
}

uint32_t Access::blocked_for(uint32_t now_s) const {
  const int32_t left = int32_t(blocked_until_ - now_s);
  return blocked_ && left > 0 ? uint32_t(left) : 0;
}

Access::Answer Access::enter(const char *code, uint32_t now_s) {
  if (blocked_for(now_s))
    return Answer::Blocked;
  if (blocked_) {
    blocked_ = false;
    errors_ = 0;
  }
  char digits[kCodeSize] = "";
  size_t count = 0;
  for (; *code; code++)
    if (*code != ' ' && count++ < kCodeSize - 1)
      digits[count - 1] = *code;
  if (*code_ && count == kCodeSize - 1 && same_secret(digits, code_, kCodeSize - 1)) {
    errors_ = 0;
    return Answer::Ok;
  }
  if (++errors_ < kMostErrors)
    return Answer::Wrong;
  blocked_ = true;
  blocked_until_ = now_s + kBlockSeconds;
  return Answer::Blocked;
}

const char *Access::open_session(const uint8_t random[16]) {
  char *token = sessions_.tokens[sessions_.next % kMostSessions];
  sessions_.next = uint8_t((sessions_.next + 1) % kMostSessions);
  for (int i = 0; i < 16; i++)
    std::snprintf(token + 2 * i, 3, "%02x", random[i]);
  return token;
}

bool Access::allowed(const char *token) const {
  if (std::strlen(token) != kTokenSize - 1)
    return false;
  for (const char *known : sessions_.tokens)
    if (*known && same_secret(known, token, kTokenSize - 1))
      return true;
  return false;
}

} // namespace pf
