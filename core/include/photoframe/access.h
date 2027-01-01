// Who may use the web interface: the names of the network that the frame creates, its password, the code on the display and
// the phones that have already entered it.
#pragma once
#include <cstddef>
#include <cstdint>

namespace pf {

// The same two characters everywhere, so that two frames in the same home do not get mixed up.
struct FrameNames {
  char network[16]; // "PhotoFrame-A7"
  char host[16];    // "photoframe-a7"
  char address[24]; // "photoframe-a7.local"
};
FrameNames names_for(const uint8_t mac[6]);

// "k7m2-p9xd", without letters and digits that look alike. random: bytes that nobody can guess.
constexpr size_t kPasswordSize = 10;
void make_password(const uint8_t random[8], char (&password)[kPasswordSize]);

// true if a page asked for with this Host header is ours. Otherwise it is a phone that looks for the internet on the frame's
// network, or another site that pretends to be the frame. ip: our address, "192.168.1.87".
bool is_our_host(const char *host, const FrameNames &names, const char *ip);

class Access {
public:
  static constexpr int kMostSessions = 8;
  static constexpr size_t kTokenSize = 33, kCodeSize = 7;
  static constexpr int kMostErrors = 5;
  static constexpr uint32_t kBlockSeconds = 60;

  // Kept in permanent memory: a phone that has already entered the code does not do it again.
  struct Sessions {
    char tokens[kMostSessions][kTokenSize] = {};
    uint8_t next = 0; // the oldest one gives up its place
  };

  // The code changes every time it appears on the display; wrong attempts are not forgiven for this.
  void new_code(uint32_t random);
  void use_code(const char *code); // the one that is already on the display. Empty = none is valid
  const char *code() const { return code_; }

  enum class Answer : uint8_t { Ok, Wrong, Blocked };
  // code: also with spaces.
  Answer enter(const char *code, uint32_t now_s);
  int attempts_left() const { return kMostErrors - errors_; }
  uint32_t blocked_for(uint32_t now_s) const; // seconds

  const char *open_session(const uint8_t random[16]);
  bool allowed(const char *token) const;
  void restore(const Sessions &sessions) { sessions_ = sessions; }
  const Sessions &sessions() const { return sessions_; }

private:
  char code_[kCodeSize] = "";
  int errors_ = 0;
  bool blocked_ = false;
  uint32_t blocked_until_ = 0;
  Sessions sessions_;
};

} // namespace pf
