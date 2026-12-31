// Just enough for the tests, without dependencies.
#pragma once
#include "photoframe/render.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

inline int g_failures = 0;
inline int g_checks = 0;

#define CHECK(condition)                                                                                                         \
  do {                                                                                                                           \
    g_checks++;                                                                                                                  \
    if (!(condition)) {                                                                                                          \
      g_failures++;                                                                                                              \
      std::printf("  FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);                                                      \
    }                                                                                                                            \
  } while (0)

#define CHECK_MSG(condition, ...)                                                                                                \
  do {                                                                                                                           \
    g_checks++;                                                                                                                  \
    if (!(condition)) {                                                                                                          \
      g_failures++;                                                                                                              \
      std::printf("  FAILED %s:%d: %s — ", __FILE__, __LINE__, #condition);                                                     \
      std::printf(__VA_ARGS__);                                                                                                  \
      std::printf("\n");                                                                                                         \
    }                                                                                                                            \
  } while (0)

inline int test_result() {
  std::printf("%d checks, %d failed\n", g_checks, g_failures);
  return g_failures ? 1 : 0;
}

inline std::vector<uint8_t> read_file(const std::string &path) {
  std::vector<uint8_t> data;
  if (FILE *f = std::fopen(path.c_str(), "rb")) {
    std::fseek(f, 0, SEEK_END);
    data.resize(std::ftell(f));
    std::rewind(f);
    data.resize(std::fread(data.data(), 1, data.size(), f));
    std::fclose(f);
  }
  return data;
}

struct Picture {
  int w, h;
  std::vector<uint8_t> rgb;
  Picture(int w, int h) : w(w), h(h), rgb(size_t(w) * h * 3) {}
  uint8_t *at(int x, int y) { return &rgb[(size_t(y) * w + x) * 3]; }
  const uint8_t *row(int y) const { return &rgb[size_t(y) * w * 3]; }
};

// Identical to test_picture() in tests/reference/src/main.rs.
inline Picture test_picture(unsigned w, unsigned h) {
  Picture p(w, h);
  for (unsigned y = 0; y < h; y++)
    for (unsigned x = 0; x < w; x++) {
      uint8_t *c = p.at(x, y);
      if (y < h / 2) {
        c[0] = x * 255 / (w - 1);
        c[1] = y * 510 / (h - 1) > 255 ? 255 : y * 510 / (h - 1);
        c[2] = (w - 1 - x) * 255 / (w - 1);
      } else if (x < w / 2) {
        c[0] = c[1] = c[2] = x * 510 / (w - 1) > 255 ? 255 : x * 510 / (w - 1);
      } else {
        const unsigned v = ((x * 7 + y * 13) ^ (x * y / 16)) & 255;
        c[0] = v;
        c[1] = 255 - v;
        c[2] = (v * 3) & 255;
      }
    }
  return p;
}
