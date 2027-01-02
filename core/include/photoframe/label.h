// What can be written over a photo: when it was taken, and its name.
#pragma once
#include "photoframe/base.h"
#include <cstring>

namespace pf {

constexpr uint8_t kDateDrawn = 1, kNameDrawn = 2; // as in the .pfr1 files

struct PhotoLabel {
  static constexpr size_t kMostName = 96; // longer names would not fit on the display anyway
  Date taken;                // year 0 = unknown
  char name[kMostName] = ""; // UTF-8
  uint8_t drawn = 0;         // kDateDrawn, kNameDrawn: what whoever converted the photo has already written on it
  bool empty() const { return taken.year == 0 && !name[0]; }
  bool operator==(const PhotoLabel &o) const { return taken == o.taken && drawn == o.drawn && std::strcmp(name, o.name) == 0; }
};

// The second one is empty, unless there are two photos on the screen.
struct PhotoLabels {
  PhotoLabel first, second;
  bool operator==(const PhotoLabels &) const = default;
};

// The white strip over the photo. Status: time, WiFi, battery and problems. Day: the day and the weather.
enum class Bar : uint8_t { None, Status, Day };
enum class BarSize : uint8_t { Normal, Small }; // of the status bar; the other one has a single size

// Where it is written on the photo.
enum class LabelPlace : uint8_t { BottomLeft, BottomCenter, BottomRight, TopLeft, TopCenter, TopRight };
constexpr int kLabelPlaceCount = 6;

// path: the file, also with its folders. Without a date in the photo, the one in the name of the file is used: many
// phones write it there, and WhatsApp removes the other one.
PhotoLabel label_for(const char *path, const Date &taken);
// Finds 20250814 or 2025-08-14, also with the time after it. Year 0 if there is no date.
Date date_in_name(const char *path);

} // namespace pf
