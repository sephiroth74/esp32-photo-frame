#include "app/names.h"
#include <cstring>
#include <initializer_list>

namespace pf {

static bool digit(char c) { return c >= '0' && c <= '9'; }

bool ends_with(const char *name, const char *extension) {
  const size_t length = std::strlen(name), tail = std::strlen(extension);
  if (length <= tail)
    return false;
  for (size_t i = 0; i < tail; i++)
    if (lower(name[length - tail + i]) != extension[i])
      return false;
  return true;
}

bool is_pfr(const char *name) { return ends_with(name, ".pfr1"); }
bool is_photo(const char *name) { return ends_with(name, ".jpg") || ends_with(name, ".jpeg") || ends_with(name, ".png"); }

bool is_other_picture(const char *name) {
  for (const char *extension : {".heic", ".heif", ".webp", ".avif", ".gif", ".bmp", ".tif", ".tiff", ".dng"})
    if (ends_with(name, extension))
      return true;
  return false;
}

int compare_names(const char *a, const char *b) {
  const char *x = a, *y = b;
  while (*x && *y) {
    if (digit(*x) && digit(*y)) {
      while (*x == '0')
        x++;
      while (*y == '0')
        y++;
      size_t n = 0, m = 0;
      while (digit(x[n]))
        n++;
      while (digit(y[m]))
        m++;
      const int order = n != m ? (n < m ? -1 : 1) : std::memcmp(x, y, n);
      if (order)
        return order;
      x += n, y += m;
    } else {
      if (lower(*x) != lower(*y))
        return uint8_t(lower(*x)) < uint8_t(lower(*y)) ? -1 : 1;
      x++, y++;
    }
  }
  if (*x || *y)
    return *x ? 1 : -1;
  return std::strcmp(a, b);
}

uint64_t mix(uint64_t v) {
  v = (v ^ (v >> 30)) * 0xBF58476D1CE4E5B9u;
  v = (v ^ (v >> 27)) * 0x94D049BB133111EBu;
  return v ^ (v >> 31);
}

uint64_t hash_path(const char *path) {
  uint64_t hash = 0xCBF29CE484222325u;
  for (; *path; path++)
    hash = (hash ^ uint8_t(*path)) * 0x100000001B3u;
  return mix(hash);
}

bool append(char *path, size_t capacity, const char *name) {
  const size_t length = std::strlen(path), more = std::strlen(name);
  const bool slash = length > 0;
  if (length + slash + more >= capacity)
    return false;
  if (slash)
    path[length] = '/';
  std::memcpy(path + length + slash, name, more + 1);
  return true;
}

size_t stem_length(const char *name) {
  const char *dot = std::strrchr(name, '.');
  return dot && dot > name ? size_t(dot - name) : std::strlen(name);
}

void tidy_name(const char *from, size_t length, size_t longest, const char *otherwise, char (&out)[kLongestTidyName + 1]) {
  for (; length && (*from == '.' || *from == ' '); from++)
    length--;
  longest = longest < kLongestTidyName ? longest : kLongestTidyName;
  if (length > longest)
    for (length = longest; (from[length] & 0xC0) == 0x80;) // not in the middle of a letter
      length--;
  while (length > 0 && (from[length - 1] == '.' || from[length - 1] == ' '))
    length--;
  for (size_t i = 0; i < length; i++)
    out[i] = uint8_t(from[i]) < 0x20 || std::strchr("/\\:*?\"<>|", from[i]) ? '-' : from[i];
  out[length] = 0;
  if (!length)
    std::strcpy(out, otherwise);
}

// ---- Whose turn it is ----

uint64_t turn_key(PhotoOrder order, uint32_t round, const char *path) {
  return order == PhotoOrder::Random ? mix(hash_path(path) + round * 0x9E3779B97F4A7C15u) : 0;
}

bool turn_before(uint64_t key_a, const char *a, uint64_t key_b, const char *b) {
  return key_a != key_b ? key_a < key_b : compare_names(a, b) < 0;
}

} // namespace pf
