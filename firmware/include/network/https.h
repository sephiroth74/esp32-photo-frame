// The only encrypted connection to the internet, for Google Drive and for the weather. It takes about 45 KB of the memory that the
// WiFi needs too: there is no room for two.
#pragma once
#include "photoframe/base.h"
#include <mutex>

namespace https {

struct Request {
  const char *who, *what; // for the serial port
  const char *url;
  const char *form = nullptr;  // the body of a POST
  const char *token = nullptr; // an authorization. Only the addresses it was given for may know it
  size_t most = 8 * 1024;      // the longest answer
};

// To be held from before the first request until its answer is no longer needed: the others wait.
std::mutex &busy();
// The number of the HTTP answer, or 0 if there was none. The answer ends with a zero, which is not counted. It may take ten
// seconds, and needs a stack of 16 KB.
template <typename Byte> int ask(const Request &request, pf::Buffer<Byte> &answer, size_t &length); // Byte: char or uint8_t

// To be called from time to time by who makes the requests: after a while the connection is closed.
void rest(bool now = false);

} // namespace https
