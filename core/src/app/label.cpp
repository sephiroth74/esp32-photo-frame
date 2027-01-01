#include "photoframe/label.h"
#include "photoframe/canvas.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace pf {

static bool digit(char c) { return c >= '0' && c <= '9'; }

static const char *file_name(const char *path) {
  const char *slash = std::strrchr(path, '/');
  return slash ? slash + 1 : path;
}

// A number of exactly so many digits at s, or -1.
static int number(const char *s, int digits) {
  int value = 0;
  for (int i = 0; i < digits; i++) {
    if (!digit(s[i]))
      return -1;
    value = value * 10 + s[i] - '0';
  }
  return value;
}

static bool valid(const Date &date) {
  static constexpr uint8_t kDays[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return date.year >= 1970 && date.year < 2100 && date.month >= 1 && date.month <= 12 && date.day >= 1 && date.day <= kDays[date.month - 1];
}

Date date_in_name(const char *path) {
  const char *name = file_name(path);
  for (const char *s = name; *s; s++) {
    if (s > name && digit(s[-1]))
      continue;
    Date date;
    date.year = number(s, 4);
    if (date.year < 0)
      continue;
    const char separator = s[4];
    const bool apart = separator == '-' || separator == '_' || separator == '.' || separator == ' ';
    const char *month = s + 4 + apart;
    date.month = number(month, 2);
    if (date.month < 0 || (apart && month[2] != separator))
      continue;
    const char *day = month + 2 + apart, *end = day + 2;
    date.day = number(day, 2);
    if (date.day < 0 || !valid(date))
      continue;
    if (!digit(*end) || (!apart && number(end, 6) >= 0 && !digit(end[6]))) // the time can follow at once: 20250814183000
      return date;
  }
  return {};
}

// A Mac can write è as an e followed by its accent: the fonts only have them together. 0 if there is no such letter.
static uint32_t compose(uint32_t letter, uint32_t accent) {
  static constexpr struct {
    uint16_t accent;
    char letters[14];
    uint8_t composed[14];
  } kAccents[] = {
      {0x300, "AEIOUaeiou", {0xC0, 0xC8, 0xCC, 0xD2, 0xD9, 0xE0, 0xE8, 0xEC, 0xF2, 0xF9}},
      {0x301, "AEIOUYaeiouy", {0xC1, 0xC9, 0xCD, 0xD3, 0xDA, 0xDD, 0xE1, 0xE9, 0xED, 0xF3, 0xFA, 0xFD}},
      {0x302, "AEIOUaeiou", {0xC2, 0xCA, 0xCE, 0xD4, 0xDB, 0xE2, 0xEA, 0xEE, 0xF4, 0xFB}},
      {0x303, "ANOano", {0xC3, 0xD1, 0xD5, 0xE3, 0xF1, 0xF5}},
      {0x308, "AEIOUaeiouy", {0xC4, 0xCB, 0xCF, 0xD6, 0xDC, 0xE4, 0xEB, 0xEF, 0xF6, 0xFC, 0xFF}},
      {0x30A, "Aa", {0xC5, 0xE5}},
      {0x327, "Cc", {0xC7, 0xE7}},
  };
  if (letter >= 0x80 || letter == 0)
    return 0;
  for (const auto &row : kAccents)
    if (row.accent == accent)
      if (const char *at = std::strchr(row.letters, int(letter)))
        return row.composed[at - row.letters];
  return 0;
}

// The old app added _ and eight hexadecimal digits to the names of its files. Eight decimal digits can also be a date, or the
// only number in the name.
static size_t without_code(const char *name, size_t length) {
  if (length < 10 || name[length - 9] != '_')
    return length;
  const size_t rest = length - 9;
  bool letters = false;
  int number = 0;
  for (size_t i = rest + 1; i < length; i++) {
    const bool letter = name[i] >= 'a' && name[i] <= 'f';
    if (!letter && !digit(name[i]))
      return length;
    letters |= letter;
    number = number * 10 + (letter ? 0 : name[i] - '0');
  }
  const bool date = valid({int16_t(number / 10000), int8_t(number / 100 % 100), int8_t(number % 100), 0});
  return letters || (!date && std::any_of(name, name + rest, digit)) ? rest : length;
}

// The names that the old app gave to its files: a type such as 6c_, the name of the photo, a code, and sometimes how the frame is
// turned. Those with two photos start with combined_.
static void without_additions(const char *&name, size_t &length) {
  const auto starts = [&](const char *with) { return length > std::strlen(with) && std::strncmp(name, with, std::strlen(with)) == 0; };
  size_t whole = length;
  for (const char *turned : {"__portrait", "__landscape"})
    if (const size_t size = std::strlen(turned); length > size && std::strncmp(name + length - size, turned, size) == 0)
      whole -= size;
  const size_t bare = without_code(name, whole);
  if (bare == whole)
    return; // not one of those
  length = bare;
  for (const char *added : {"combined_", "6c_", "bw_"})
    if (starts(added))
      name += std::strlen(added), length -= std::strlen(added);
}

PhotoLabel label_for(const char *path, const Date &taken) {
  PhotoLabel label;
  label.taken = valid(taken) ? Date{taken.year, taken.month, taken.day, 0} : date_in_name(path);
  const char *name = file_name(path), *dot = std::strrchr(name, '.');
  size_t length = dot && dot > name ? size_t(dot - name) : std::strlen(name);
  if (dot && std::strcmp(dot, ".pfr1") == 0)
    without_additions(name, length);
  const char *const end = name + length;
  size_t size = 0, last_size = 0;
  for (uint32_t last = 0; name < end;) {
    const char *start = name;
    const uint32_t code = next_codepoint(name);
    const size_t bytes = size_t(name - start);
    if (code < 0x20 || name > end)
      continue;
    if (const uint32_t whole = compose(last, code)) {
      size = last_size;
      label.name[size++] = char(0xC0 | whole >> 6);
      label.name[size++] = char(0x80 | (whole & 0x3F));
      last = 0;
      continue;
    }
    if (size + bytes + 1 >= PhotoLabel::kMostName) // one byte more, for an accent that may follow
      break;
    std::memcpy(label.name + size, start, bytes);
    last_size = size, last = code;
    size += bytes;
  }
  label.name[size] = 0;
  return label;
}

} // namespace pf
