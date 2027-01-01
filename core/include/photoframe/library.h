// The photos in a folder, for example the SD card: which one comes next, and the copies already converted for the panel.
//
// Copies are kept in the hidden folder .photoframe. The photos themselves are only read, never changed or deleted.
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

class Library {
public:
  static constexpr int kMostTries = 10; // photos that cannot be opened, before giving up until the next time
  static constexpr int kWindow = 32;    // photos after the current one, where its partner is looked for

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
  };

  // How the last photo tried went.
  struct Outcome {
    Status status = Status::Ok;
    bool known = false;     // from a copy already converted, or known as unreadable without trying
    bool converted = false; // now, from the photo
    bool saved = false;     // a new copy was written
    bool pair = false;      // there are two photos
    PhotoLabels labels;     // in a pair, also of the other one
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

  bool is_example(const char *path, bool only_turned, PhotoLabel &label) const;
  bool scan(const PhotoPosition &after);
  bool scan_folder(const PhotoPosition &after, char *path, int depth);
  void consider(const PhotoPosition &after, const char *path);
  bool before(uint64_t key_a, const char *a, uint64_t key_b, const char *b) const;
  uint64_t key_for(uint32_t round, const char *path) const;
  bool responds() const;

  // The photos in found_ that can go with the one being opened.
  struct Others {
    int from = 0, to = 0;
  };
  int find(uint64_t name, int from) const;
  Status open(PhotoPosition &position, Others others, Frame &frame);
  bool open_pair(FileReader &file, uint64_t name, uint32_t origin, Others others, Frame &frame, uint64_t &partner, Status &status);
  bool too_large(const FileReader &file, const PhotoInfo &info) const;
  bool turned(const PhotoInfo &info) const;
  bool known_failure(uint64_t name, uint32_t origin, Status &status) const;
  bool read_copy(uint64_t name, uint32_t origin, Frame &frame) const;
  uint32_t origin_of(const FileReader &file) const;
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
  int found_count_ = 0;
  size_t photos_ = 0, others_ = 0; // others: files that no version of the frame can show, like HEIC
  Buffer<Copy> copies_;
  size_t copy_count_ = 0;
};

// Folders with photos inside folder, those inside them included, in order of name: "2025", "2025/sea". Returns how many.
struct FolderName {
  char path[128];
};
int list_folders(const char *folder, FolderName *names, int most);

} // namespace pf
