// The address of the page that ends with .local. Whoever looks for it asks for two addresses, an IPv4 and an IPv6 one. The frame
// only has the first. If nobody says that the other one does not exist, computers wait for it five seconds, every time.
#pragma once
#include <cstddef>
#include <cstdint>

namespace pf {

constexpr size_t kMostNoIpv6 = 128; // bytes of the answer

// query: a packet that arrived on the port of mDNS. host: "photoframe-a7". to_all: whether the answer goes to everybody, as with
// those who ask from that same port, or only to whoever asked. Returns the size of the answer: 0 = there is nothing to say.
size_t say_no_ipv6(const uint8_t *query, size_t size, const char *host, bool to_all, uint8_t (&answer)[kMostNoIpv6]);

} // namespace pf
