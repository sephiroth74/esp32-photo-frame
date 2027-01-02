// The photos in the chosen folder of Google Drive.
//
// The frame keeps their list, so it knows which one comes next without asking Google. It downloads them a few at a time, before
// their turn, into a folder that Library then reads like any other: without internet the photos go on changing among those.
#pragma once
#include "photoframe/drive.h"
#include "photoframe/library.h"

namespace pf {

struct DrivePhoto {
  enum class Kind : uint8_t {
    Prepared, // a .pfr1 file, which is downloaded as it is
    Readable, // JPEG
    Other,    // HEIC and the like: only Google can make a JPEG of it
    Png,      // the board can read it. In the JPEG made by Google what is transparent becomes black
  };
  const char *path; // once downloaded, in the folder of the frame. It ends with .jpg, unless it is Prepared
  const char *id;
  Kind kind = Kind::Other;
  Size size; // of the original, before turning it upright; 0 = unknown
  uint32_t bytes = 0;
  Date taken;
  bool unavailable = false; // Google could not give it
};

// All the photos in a folder and in those inside it. First Google is asked as many times as it takes; then the list is a file.
class DriveList {
public:
  static constexpr size_t kMostPhotos = 5000; // the others are left out
  static constexpr int kMostFolders = 300;
  struct Summary {
    char folder[kMostDriveId] = "";
    uint32_t photos = 0;
    int64_t checked = 0; // when Google was asked
  };

  // ---- From Google ----
  bool start(const char *folder, bool converts = true); // otherwise only .pfr1 files are of use
  bool ask(Buffer<char> &address) const; // what to ask now
  bool read(const char *answer, size_t length);
  bool more() const { return place_ < place_count_; } // there is something else to ask
  bool finish(int64_t now);

  // ---- From a file ----
  bool load(const char *path);
  bool save(const char *temporary, const char *path) const;
  static bool peek(const char *path, Summary &summary); // without reading the rest

  // ---- The photos ----
  const Summary &summary() const { return summary_; }
  size_t count() const { return count_; }
  DrivePhoto operator[](size_t i) const;
  int find(const char *path) const; // -1 = it is not there
  // The photo has not changed since the other list.
  bool same(size_t i, const DriveList &other, size_t j) const { return records_[i].stamp == other.records_[j].stamp; }
  void give_up(size_t i) { records_[i].unavailable = true; }
  // The first ones after the position, in the order of Library; after the last one, those of the next round.
  int next_ones(const PhotoPosition &position, PhotoOrder order, uint16_t *which, int most) const;
  void swap(DriveList &other);

private:
  struct Record {
    uint64_t name = 0; // fingerprint of the path. The list is in this order
    uint32_t path = 0, id = 0; // in text_
    uint32_t stamp = 0, bytes = 0;
    uint16_t width = 0, height = 0, year = 0;
    uint8_t month = 0, day = 0;
    DrivePhoto::Kind kind = DrivePhoto::Kind::Other;
    bool unavailable = false;
    uint8_t unused[6] = {};
  };
  // A folder to look into.
  struct Place {
    char id[kMostDriveId] = "";
    uint32_t path = 0; // in text_
    int depth = 0;
  };
  static_assert(sizeof(Record) == 40);

  bool write(const char *text, uint32_t &at);
  bool add_folder(const char *id, const char *name);
  bool add_photo(const char *id, const char *name, const char *kind, Record &record);
  bool separate_names();
  const char *text(uint32_t at) const { return text_.data() + at; }

  Summary summary_;
  Buffer<Record> records_;
  Buffer<char> text_, page_; // page_: of the answer to ask for
  size_t count_ = 0, text_used_ = 0;
  Buffer<Place> places_;
  int place_ = 0, place_count_ = 0;
  bool converts_ = true;
};

// What the board does for DrivePhotos.
class DriveHost {
public:
  virtual ~DriveHost() = default;
  // The folder with the downloaded photos, which others may use as well: nullptr = it is not possible now. Never open while
  // waiting for Google.
  virtual const char *open() = 0;
  virtual void close() = 0;
  virtual size_t room() = 0; // bytes that photos can still take; only while it is open
  // with_permission: the address is of the Drive, and has to know who is asking. Otherwise it must not know it.
  virtual DriveAnswer get(const char *address, bool with_permission, size_t most, Buffer<uint8_t> &data, size_t &length) = 0;
  // Between one thing and the next. false = there is something more urgent: the rest will be done another time.
  virtual bool go_on() = 0;
};

class DrivePhotos {
public:
  static constexpr int kMostAhead = 16;
  static constexpr char kList[] = ".list"; // in the folder with the photos

  struct Config {
    const char *folder = ""; // the one chosen in the Drive
    const Panel *panel = nullptr;
    PhotoOrder order = PhotoOrder::Random;
    PhotoLimits limits; // of the originals that the frame can open
    bool converts = true; // otherwise only .pfr1 files are of use
    size_t usual = 300 * 1024; // bytes of the small copies that Google makes, more or less
  };
  struct Turn {
    PhotoPosition position; // of the last photo that came in its turn
    PhotoPaths shown;       // these stay
  };
  // What there is without asking Google.
  struct Stock {
    bool listed = false; // the list is the one of the chosen folder
    DriveList::Summary list;
    int missing = 0;     // of the next ones
    int ready = -1;      // already downloaded, if it was asked to count them
  };
  struct Outcome {
    DriveAnswer answer = DriveAnswer::Ok;
    bool complete = false; // nothing else to do for now
    int downloaded = 0;
  };

  DrivePhotos(DriveHost &host, const Config &config) : host_(host), config_(config) {}

  // ahead: how many photos should be ready. false if the folder cannot be opened.
  bool look(const Turn &turn, int ahead, Stock &stock, bool count = false);
  // again: Google is asked for the list even if there is one. now: seconds since 1970.
  Outcome fetch(const Turn &turn, int ahead, bool again, int64_t now);

private:
  struct Wanted {
    uint16_t which[kMostAhead];
    int count = 0;
  };
  bool read_list(const char *folder);
  bool listed() const;
  bool is_there(const char *folder, const char *path) const;
  void find_missing(const char *folder, const Turn &turn, int ahead, Wanted &wanted);
  DriveAnswer ask_list(int64_t now);
  bool use_list(DriveList &list);
  void delete_old(const char *folder, const DriveList &list);
  DriveAnswer ask_link(const DrivePhoto &photo, Buffer<char> &link);
  DriveAnswer download_link(const Buffer<char> &link, Buffer<uint8_t> &data, size_t &length);
  DriveAnswer download_original(const DrivePhoto &photo, Buffer<uint8_t> &data, size_t &length);
  bool opens(const DrivePhoto &photo) const;
  bool better_whole(const DrivePhoto &photo) const;
  void leave_out_what_does_not_fit(const char *folder, const Turn &turn, Wanted &wanted);
  bool keep(const Turn &turn, size_t which, const Buffer<uint8_t> &data, size_t length);
  bool make_room(const char *folder, const Turn &turn, size_t which, size_t bytes);

  DriveHost &host_;
  Config config_;
  DriveList list_;
  bool loaded_ = false;
  size_t room_ = 0;
  bool room_known_ = false;
};

// Deletes a folder and everything in it. true if it is no longer there.
bool erase_folder(const char *path);

// An EXIF block that says only when a photo was taken, to be written after the first two bytes of a JPEG.
constexpr size_t kExifDateBytes = 74;
void write_exif_date(const Date &date, uint8_t (&block)[kExifDateBytes]);

} // namespace pf
