// The photos in a folder, for example the SD card: which one comes next, and the copies already converted for the panel.
//
// Copies are kept in the hidden folder .photoframe. The photos themselves are only read, never changed or deleted.
#pragma once
#include "photoframe/pfr.h"
#include "photoframe/reader.h"
#include "photoframe/render.h"

namespace pf {

enum class PhotoOrder : uint8_t {
  Random, // without repeating until all have been shown
  Name,
};

// The last photo reached. It must be kept during sleep: nothing else is needed to find the next one, even if photos are
// added or deleted in the meantime.
struct PhotoPosition {
  static constexpr size_t kMostPath = 512;
  uint32_t round = 0;         // changes the random order every time all the photos have been shown. Start from any number
  char path[kMostPath] = ""; // inside the folder
  bool operator==(const PhotoPosition &) const = default;
};

class Library {
public:
  static constexpr int kMostTries = 10; // photos that cannot be opened, before giving up until the next time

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
    bool keep_copies = true;
  };

  // How the last photo tried went.
  struct Outcome {
    Status status = Status::Ok;
    bool known = false;     // from a copy already converted, or already known as unreadable
    bool converted = false; // now, from the photo
    bool saved = false;     // a new copy was written
  };

  explicit Library(const Config &config) : config_(config) {}

  // Loads the first photo after position that can be opened, and moves position there.
  Result next(PhotoPosition &position, Frame &frame);
  // Loads the photo at position again.
  Status load(const PhotoPosition &position, Frame &frame);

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

  bool scan(const PhotoPosition &after);
  bool scan_folder(const PhotoPosition &after, char *path, int depth);
  void consider(const PhotoPosition &after, const char *path);
  bool before(uint64_t key_a, const char *a, uint64_t key_b, const char *b) const;
  uint64_t key_for(uint32_t round, const char *path) const;
  bool responds() const;

  Status open_photo(const char *path, Frame &frame);
  uint32_t origin_of(const FileReader &file) const;
  bool full_path(const char *path, char *out) const;
  bool copy_path(uint64_t name, const char *extension, char *out) const;
  bool make_folders(uint64_t name) const;
  bool save(uint64_t name, uint32_t origin, const Frame &frame) const;
  bool save_failure(uint64_t name, uint32_t origin, Status status) const;
  void list_copies(unsigned group);
  void delete_unused(unsigned group) const;

  Config config_;
  Outcome outcome_;
  Buffer<Found> found_; // the first ones after the position
  int found_count_ = 0;
  size_t photos_ = 0, others_ = 0; // others: files that no version of the frame can show, like HEIC
  Buffer<Copy> copies_;
  size_t copy_count_ = 0;
};

} // namespace pf
