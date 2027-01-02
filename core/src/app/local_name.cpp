#include "photoframe/local_name.h"
#include "names.h"
#include <cstring>

namespace pf {

// RFC 6762, section 6.1. The numbers of the kinds of record are those of DNS.
constexpr int kIpv6 = 28, kNsec = 47, kHttps = 65, kInternet = 1;
constexpr size_t kHeader = 12;

struct Query {
  const uint8_t *data;
  size_t size, at = kHeader;
  bool ok = true;

  int byte(size_t i) {
    if (i < size)
      return data[i];
    ok = false;
    return 0;
  }
  int pair(size_t i) { return byte(i) << 8 | byte(i + 1); }

  // Goes past a name, and says whether it is this one. Names may end with the place of something already written in the packet:
  // only backwards, otherwise a packet made on purpose would never end.
  bool name(const char *const (&parts)[2]) {
    bool same = true, jumped = false;
    size_t from = at;
    for (int part = 0;; part++) {
      const int length = byte(from);
      if (!ok)
        return false;
      if (length >= 0xC0) {
        const size_t to = size_t(pair(from) & 0x3FFF);
        if (!jumped)
          at = from + 2;
        jumped = true;
        if (!ok || to >= from || part > 64)
          return ok = false;
        from = to;
        part--;
        continue;
      }
      if (length > 63)
        return ok = false;
      from++;
      if (!length) {
        if (!jumped)
          at = from;
        return same && part == 2;
      }
      same = same && part < 2 && strlen(parts[part]) == size_t(length);
      for (int i = 0; i < length; i++) {
        const int c = byte(from + size_t(i));
        same = same && lower(char(c)) == lower(parts[part][i]);
      }
      from += size_t(length);
    }
  }
};

size_t say_no_ipv6(const uint8_t *data, size_t size, const char *host, bool to_all, uint8_t (&answer)[kMostNoIpv6]) {
  Query query = {data, size};
  const int questions = query.pair(4);
  if (size < kHeader || (data[2] & 0xF8) || (!to_all && questions != 1)) // an answer, or something else than a question
    return 0;
  const char *const parts[2] = {host, "local"};
  int asked = 0;
  for (int i = 0; i < questions && query.ok; i++) {
    const bool ours = query.name(parts);
    const int kind = query.pair(query.at);
    query.at += 4;
    if (ours && query.ok && query.at <= size && (kind == kIpv6 || kind == kHttps))
      asked = kind;
  }
  const size_t length = strlen(host);
  if (!asked || length > 24)
    return 0;

  uint8_t *to = answer;
  const auto pair = [&to](int value) { *to++ = uint8_t(value >> 8), *to++ = uint8_t(value); };
  const auto name = [&to, host, length] {
    *to++ = uint8_t(length);
    memcpy(to, host, length);
    memcpy(to += length, "\5local", 7);
    to += 7;
  };
  pair(to_all ? 0 : data[0] << 8 | data[1]);
  pair(0x8400); // an answer, from who knows
  pair(!to_all), pair(1), pair(0), pair(0);
  if (!to_all)
    name(), pair(asked), pair(kInternet);
  name();
  pair(kNsec);
  pair(to_all ? 0x8000 | kInternet : kInternet); // it takes the place of what they knew
  pair(0), pair(to_all ? 120 : 10);              // seconds
  pair(int(length) + 8 + 3);
  name();
  *to++ = 0, *to++ = 1, *to++ = 0x40; // of this name there is only the IPv4 address
  return size_t(to - answer);
}

} // namespace pf
