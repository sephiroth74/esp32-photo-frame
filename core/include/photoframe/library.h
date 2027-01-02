// The photos in a folder, for example the SD card: which one comes next, and the copies already converted for the panel.
//
// Copies are kept in the hidden folder .photoframe, with what people adjusted for a single photo. The photos themselves are
// never changed, and only erase() deletes them.
#pragma once
#include "photoframe/exif.h"
#include "photoframe/label.h"
#include "photoframe/pfr.h"
#include "photoframe/reader.h"
#include "photoframe/render.h"

namespace pf {

enum class PhotoOrder : uint8_t {
  Random, // without repeating until all have been shown
  Name,
};

// Photos beyond these are skipped without trying to convert them.
struct PhotoLimits {
  size_t bytes = SIZE_MAX;
  int64_t pixels = INT64_MAX;
};

// The last photo reached. It must be kept during sleep: nothing else is needed to find the next one, even if photos are
// added or deleted in the meantime.
struct PhotoPosition {
  static constexpr size_t kMostPath = 512;
  uint32_t round = 0;         // changes the random order every time all the photos have been shown. Start from any number
  char path[kMostPath] = ""; // inside the folder
  uint64_t partner = 0;      // a photo after this one, already shown in a pair: it is skipped when its turn comes.
                             // It is Library::fingerprint(path)
  bool operator==(const PhotoPosition &) const = default;
};

// Where the photos on the display are, inside the folder: one, or the two of a pair. The first one may not be the one at
// PhotoPosition: people can choose another one.
struct PhotoPaths {
  char first[PhotoPosition::kMostPath] = "", second[PhotoPosition::kMostPath] = "";
  bool operator==(const PhotoPaths &o) const { return !std::strcmp(first, o.first) && !std::strcmp(second, o.second); }
};

// What people adjusted for one photo. kSame, Same and kSameDither: like all the others.
struct PhotoOwn {
  enum class Fit : uint8_t { Same, Pairs, Crop, Whole };
  static constexpr float kSame = -1;
  static constexpr int kSameDither = -1;
  float brightness = kSame, contrast = kSame, saturation = kSame;
  Fit fit = Fit::Same;
  float strength = kSame;
  int dither = kSameDither; // or a Dither
  // The photo that people want on the screen together with this one, whatever fit says. second: the other one goes first. Only
  // Library::join() changes them.
  char with[PhotoPosition::kMostPath] = "";
  bool second = false;
  bool operator==(const PhotoOwn &o) const {
    return brightness == o.brightness && contrast == o.contrast && saturation == o.saturation && fit == o.fit && strength == o.strength &&
           dither == o.dither && !std::strcmp(with, o.with) && second == o.second;
  }
};

struct ListedPhoto {
  const char *path;
  size_t bytes;
  int64_t changed; // date of the file, in seconds
  Status status;   // why it cannot be shown, as far as is known
  const char *with = ""; // people put these two together
};

class Library {
public:
  static constexpr int kMostTries = 10; // photos that cannot be opened, before giving up until the next time
  static constexpr int kWindow = 32;    // photos after the current one, where its partner is looked for
  static constexpr size_t kLongestName = 103; // bytes, without the extension

  enum class Result : uint8_t {
    Shown,
    NoPhotos,
    NoneReadable, // there are files, but no photo can be opened
    Failed,       // the folder cannot be read: the card was removed, or it is faulty
  };

  // Converts a photo that is not a .pfr1. The frame is already white and as large as the panel.
  using Convert = Status (*)(Reader &file, const Panel &panel, const RenderOptions &options, Frame &frame);

  struct Config {
    const char *folder = "";
    const char *inside = ""; // only the photos in this folder inside the other one; empty = all
    const Panel *panel = nullptr;
    RenderOptions options;
    PhotoOrder order = PhotoOrder::Random;
    Convert convert = nullptr; // nullptr = only .pfr1 files
    PhotoLimits limits;
    // Two photos turned the other way from the frame share the screen: one of them and the next one in the same order. A
    // photo left alone is drawn as options say. .pfr1 files never make pairs.
    bool pairs = false;
    bool keep_copies = true;
    // For add(): the folder where new photos go, unless inside says another one, and how long their names can be.
    const char *new_photos = "Photo Frame";
    size_t longest_name = kLongestName;
  };

  // How the last photo tried went.
  struct Outcome {
    Status status = Status::Ok;
    bool known = false;     // from a copy already converted, or known as unreadable without trying
    bool converted = false; // now, from the photo
    bool saved = false;     // a new copy was written
    bool pair = false;      // there are two photos
    PhotoLabels labels;     // in a pair, also of the other one
    PhotoPaths paths;       // the same. The first one may not be the one at the position: see join()
  };

  explicit Library(const Config &config) : config_(config) {}
  static uint64_t fingerprint(const char *path);
  static bool prepared(const char *path); // a .pfr1 file: the settings cannot change its colors

  // Loads the first photo after position that can be opened, and moves position there.
  Result next(PhotoPosition &position, Frame &frame);
  // Loads the photo at position again, with the same partner if it is still there.
  Status load(PhotoPosition &position, Frame &frame);

  // A photo that the frame converts, to see what the settings do: the n-th starting from the one at position, among all or
  // only among those turned the other way from the frame. false if there are no more.
  bool example(const PhotoPosition &position, bool only_turned, int n, char (&path)[PhotoPosition::kMostPath], PhotoLabel &label);

  // ---- For who manages the photos ----

  // All the files that could be photos, in no particular order. false if the folder cannot be read.
  bool list(void *to, void (*use)(void *to, const ListedPhoto &photo));
  // Writes a new photo in the chosen folder, or in one of its own: path says where. The name is changed if it cannot be used
  // or if there is already another photo with the same one. If the same photo is already there, nothing happens.
  Status add(const char *name, const uint8_t *data, size_t bytes, char (&path)[PhotoPosition::kMostPath]) const;
  // Also its copies. true if it is no longer there.
  bool erase(const char *path) const;
  void erase_others(const PhotoPaths &kept);
  PhotoOwn own(const char *path) const;
  bool set_own(const char *path, const PhotoOwn &own) const;
  // From now on these two share the screen, first above or on the left, when it is the turn of first. It lasts as long as both
  // are there and at least one is turned the other way from the frame. The other one may not be: it is cropped to fill its half.
  // Each of them leaves the one it was with: if second is empty, this is all. BadArgument if they cannot share the screen.
  Status join(const char *first, const char *second) const;
  // Width and height, as people see it.
  bool size_of(const char *path, Size &size) const;
  // Paths that arrive from outside must not lead to other files.
  static bool valid(const char *path);

  const Outcome &outcome() const { return outcome_; }
  size_t photos() const { return photos_; } // found by next()

private:
  struct Found {
    uint64_t key = 0;
    char path[PhotoPosition::kMostPath] = "";
  };
  struct Copy {
    uint64_t name = 0;
    bool used = false;
  };
  // How to convert one photo.
  struct Way {
    RenderOptions options;
    bool pairs;
    bool joined; // maybe: see chosen_with()
  };
  // The photo that shares the screen with another one because people want it.
  struct Companion {
    bool found = false, second = false; // second: of the two, the other one goes first
    char path[PhotoPosition::kMostPath] = "";
  };

  bool can_open(const char *path, PhotoInfo &info) const;
  bool is_example(const char *path, bool only_turned, PhotoLabel &label) const;
  bool scan(const PhotoPosition &after);
  bool scan_folder(const PhotoPosition &after, char *path, int depth);
  void consider(const PhotoPosition &after, const char *path);
  bool responds() const;

  // The photos in found_ that can go with the one being opened.
  struct Others {
    int from = 0, to = 0;
  };
  int find(uint64_t name, int from) const;
  Status open(PhotoPosition &position, const Companion &companion, Others others, Frame &frame);
  // The one of a pair that is being opened.
  struct First {
    FileReader &file;
    uint64_t name;
    uint32_t origin;
    const RenderOptions &options;
  };
  enum class Tried : uint8_t { Done, Unsuitable, Failed };
  bool open_pair(First &first, Others others, Frame &frame, uint64_t &partner, Status &status);
  Tried open_with(First &first, const char *path, bool chosen, Frame &frame, Status &status);
  bool chosen_with(const char *path, PhotoOwn &own) const;
  void look_for(const char *path, Companion &companion) const;
  bool can_share(const char *first, const char *second) const;
  bool leave(const char *path) const;
  Way way_for(uint64_t name) const;
  PhotoOwn read_own(uint64_t name) const;
  void list_one(const char *path, const char *full, size_t bytes, int64_t changed) const;
  void list_notes();
  void forget(uint64_t name) const;
  bool too_large(const Reader &file, const PhotoInfo &info) const;
  bool turned(const PhotoInfo &info) const;
  bool known_failure(uint64_t name, uint32_t origin, Status &status) const;
  bool read_copy(uint64_t name, uint32_t origin, Frame &frame) const;
  uint32_t origin_of(const FileReader &file, const RenderOptions &options) const;
  bool full_path(const char *path, char *out) const;
  bool copy_path(uint64_t name, const char *extension, char *out) const;
  bool make_folders(uint64_t name) const;
  bool save(uint64_t name, uint32_t origin, const Frame &frame) const;
  bool save_failure(uint64_t name, uint32_t origin, Status status) const;
  void note_failure(uint64_t name, uint32_t origin, Status status) const;
  void list_copies(unsigned group);
  void delete_unused(unsigned group) const;

  Config config_;
  Outcome outcome_;
  Buffer<Found> found_; // the first ones after the position
  bool only_originals_ = false; // .pfr1 files are not considered
  void (*listing_)(void *to, const ListedPhoto &photo) = nullptr; // instead of looking for the next one
  void *listing_to_ = nullptr;
  Buffer<uint64_t> failures_; // photos that could not be opened the last time
  Buffer<uint64_t> joined_;   // photos that people put together with another one
  size_t failure_count_ = 0, joined_count_ = 0;
  int found_count_ = 0;
  size_t photos_ = 0, others_ = 0; // others: files that no version of the frame can show, like HEIC
  Buffer<Copy> copies_;
  size_t copy_count_ = 0;
};

// Date and name to write over a photo converted elsewhere, which may say what it was made from. path: otherwise its own name.
PhotoLabels labels_of(const PfrHeader &header, const PfrDetails &details, const char *path);

// Folders with photos inside folder, those inside them included, in order of name: "2025", "2025/sea". Returns how many.
struct FolderName {
  char path[128];
};
int list_folders(const char *folder, FolderName *names, int most);

} // namespace pf
