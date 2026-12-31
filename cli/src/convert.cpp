// Commands convert, validate and preview.
#include "commands.h"
#include "photo.h"
#include "photoframe/pfr.h"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <iostream>
#include <mutex>
#include <set>
#include <thread>

namespace fs = std::filesystem;
using namespace pf;

namespace {

const char *describe(Status status) {
  switch (status) {
  case Status::Ok: return "ok";
  case Status::OutOfMemory: return "out of memory";
  case Status::BadMagic: return "not a .pfr1 file";
  case Status::BadVersion: return "unknown format version";
  case Status::BadHeader:
  case Status::BadHeaderCrc: return "damaged header";
  case Status::BadPayloadCrc:
  case Status::BadPixel: return "damaged image";
  case Status::Truncated: return "incomplete file";
  case Status::WrongPanel: return "made for another panel";
  default: return "internal error";
  }
}

struct Settings {
  const Panel *panel;
  uint8_t rotation;
  Size view;
  Fit opposite;
  RenderOptions render;
  bool faces, preview;
  fs::path folder;
};

// A file to produce: one photo, or a pair.
struct Job {
  std::vector<fs::path> photos;
  std::string name;
};

bool to_number(const std::string &text, float low, float high, float &value) {
  char *end = nullptr;
  value = std::strtof(text.c_str(), &end);
  return !text.empty() && *end == '\0' && value >= low && value <= high;
}

bool read_settings(const Args &args, Settings &s, unsigned &jobs) {
  const auto fail = [](const std::string &message) {
    std::cerr << message << "\n";
    return false;
  };
  static const std::set<std::string> known = {"output", "panel", "orientation", "opposite", "faces", "dither", "strength",
                                              "palette", "brightness", "contrast", "saturation", "preview", "jobs"};
  for (const auto &option : args.options)
    if (!known.count(option.first))
      return fail("Unknown option: --" + option.first);
  const auto one_of = [&](const char *name, std::initializer_list<const char *> values, int &index) {
    const std::string value = args.get(name, *values.begin());
    index = int(std::find(values.begin(), values.end(), value) - values.begin());
    return index < int(values.size()) || fail(std::string("Invalid value for --") + name + ": " + value);
  };
  int orientation, opposite, faces, palette, preview;
  s.panel = find_panel(args.get("panel", "GDEP073E01").c_str());
  if (!s.panel)
    return fail("Unknown panel: " + args.get("panel", ""));
  if (!one_of("orientation", {"portrait", "landscape"}, orientation) || !one_of("opposite", {"pair", "whole", "crop"}, opposite) ||
      !one_of("faces", {"yes", "no"}, faces) || !one_of("palette", {"ideal", "measured"}, palette) ||
      !one_of("preview", {"no", "yes"}, preview))
    return false;
  s.render = suggested_options(*s.panel);
  if (!parse_dither(args.get("dither", to_string(s.render.dither)).c_str(), s.render.dither))
    return fail("Unknown dithering: " + args.get("dither", ""));
  if (palette == 1 && !s.panel->measured)
    return fail(std::string("There are no measured colors for ") + s.panel->id);
  float count = 0;
  const auto number = [&](const char *name, float most, float &value) { // unchanged if the option is missing
    const std::string text = args.get(name, "");
    return text.empty() || to_number(text, 0, most, value);
  };
  if (!number("strength", 2, s.render.strength) || !number("brightness", 4, s.render.brightness) ||
      !number("contrast", 4, s.render.contrast) || !number("saturation", 4, s.render.saturation) || !number("jobs", 64, count))
    return fail("Invalid number");
  jobs = count >= 1 ? unsigned(count) : std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); // ~100 MB per 12 MP photo
  s.rotation = s.render.rotation = rotation_for(*s.panel, orientation == 0);
  s.view = s.panel->viewer(s.rotation);
  s.opposite = opposite == 0 ? Fit::Pair : (opposite == 1 ? Fit::Whole : Fit::Crop);
  s.render.palette = palette == 1 ? s.panel->measured : nullptr;
  s.faces = faces == 0;
  s.preview = preview == 1;
  if (args.get("output", "").empty())
    return fail("Missing --output FOLDER");
  s.folder = args.get("output", "");
  return true;
}

// All the given photos, sorted by name. Folders are read together with their subfolders.
std::vector<fs::path> find_photos(const Args &args, std::vector<std::string> &problems) {
  std::vector<fs::path> photos;
  for (const std::string &file : args.files) {
    std::error_code error;
    if (fs::is_directory(file, error)) {
      std::vector<fs::path> inside;
      for (auto it = fs::recursive_directory_iterator(file, fs::directory_options::skip_permission_denied, error);
           it != fs::recursive_directory_iterator(); it.increment(error))
        if (it->path().filename().string()[0] != '.' && it->is_regular_file(error) && is_photo(it->path()))
          inside.push_back(it->path());
      std::sort(inside.begin(), inside.end());
      photos.insert(photos.end(), inside.begin(), inside.end());
    } else if (fs::is_regular_file(file, error)) {
      photos.push_back(file);
    } else {
      problems.push_back(file + ": not found");
    }
  }
  return photos;
}

std::vector<Job> plan(const Settings &s, const std::vector<fs::path> &photos, std::vector<std::string> &problems) {
  std::vector<Job> jobs;
  std::set<std::string> names;
  const auto add = [&](std::vector<fs::path> files) {
    std::string base;
    for (const fs::path &file : files)
      base += (base.empty() ? "" : "+") + file.stem().string().substr(0, 100);
    std::string name = base;
    for (int i = 2; !names.insert(name).second; i++) // same name in different folders, or .jpg and .heic
      name = base + "-" + std::to_string(i);
    jobs.push_back({std::move(files), name});
  };
  fs::path single; // waiting for a companion
  for (const fs::path &file : photos) {
    Photo photo;
    if (!probe_photo(file, photo)) {
      problems.push_back(file.string() + ": not a readable photo");
      continue;
    }
    if (s.opposite != Fit::Pair || !wants_pair(s.view, upright_size(photo.stored, photo.exif))) {
      add({file});
    } else if (single.empty()) {
      single = file;
    } else {
      add({single, file});
      single.clear();
    }
  }
  if (!single.empty())
    add({single});
  return jobs;
}

// A temporary file first, then the final name: an interruption leaves no half-written files.
bool write_file(const fs::path &file, const Buffer<uint8_t> &data) {
  const fs::path temp = file.string() + ".tmp";
  std::error_code error;
  {
    std::ofstream out(temp, std::ios::binary);
    out.write(reinterpret_cast<const char *>(data.data()), std::streamsize(data.size()));
    if (!out.flush()) {
      fs::remove(temp, error);
      return false;
    }
  }
  fs::rename(temp, file, error);
  return !error;
}

std::string run_job(const Settings &s, const Job &job) {
  Frame frame;
  if (frame.create(*s.panel) != Status::Ok)
    return describe(Status::OutOfMemory);
  for (size_t i = 0; i < job.photos.size(); i++) {
    Photo photo;
    if (!load_photo(job.photos[i], s.faces, photo))
      return job.photos[i].filename().string() + " cannot be opened";
    const Size upright = upright_size(photo.stored, photo.exif);
    RenderOptions options = s.render;
    options.exif = photo.exif;
    options.focus = photo.faces;
    if (job.photos.size() == 2)
      options.dest = pair_slot(s.view, int(i), s.panel->ppi * 20 / 254);
    else if (s.opposite != Fit::Crop && wants_pair(s.view, upright))
      options.dest = contain_rect(s.view, upright);
    Renderer renderer;
    const Status status = renderer.begin(*s.panel, photo.stored, options, frame);
    if (status != Status::Ok)
      return describe(status);
    for (int y = 0; y < photo.stored.h; y++)
      renderer.push(&photo.rgb[size_t(y) * photo.stored.w * 3]);
  }
  Buffer<uint8_t> file;
  if (!pfr_encode(frame, pfr_header_for(frame, s.rotation), file))
    return describe(Status::OutOfMemory);
  if (!write_file(s.folder / (job.name + ".pfr1"), file) ||
      (s.preview && !write_png(s.folder / (job.name + ".png"), frame, *s.panel, s.rotation)))
    return "cannot write to " + s.folder.string();
  return "";
}

// Panel with the size and colors of a file; nullptr if none matches.
const Panel *panel_for(const PfrHeader &header) {
  for (size_t i = 0; const Panel *panel = panel_at(i); i++)
    if (header.fits(*panel))
      return panel;
  return nullptr;
}

Status read_pfr(const std::string &file, Frame &frame, PfrHeader &header) {
  std::ifstream in(file, std::ios::binary);
  PfrReader reader(frame);
  std::vector<char> block(64 * 1024);
  while (in.read(block.data(), std::streamsize(block.size())), in.gcount() > 0)
    if (reader.feed(reinterpret_cast<const uint8_t *>(block.data()), size_t(in.gcount())) != Status::Ok)
      break;
  header = reader.header();
  return reader.finish();
}

} // namespace

int command_convert(const Args &args) {
  Settings settings;
  unsigned threads = 1;
  if (!read_settings(args, settings, threads))
    return 2;
  if (args.files.empty()) {
    std::cerr << "Give at least one photo or folder\n";
    return 2;
  }
  std::error_code error;
  fs::create_directories(settings.folder, error);
  if (!fs::is_directory(settings.folder)) {
    std::cerr << "Cannot create " << settings.folder.string() << "\n";
    return 1;
  }

  std::vector<std::string> problems;
  const std::vector<Job> jobs = plan(settings, find_photos(args, problems), problems);
  std::atomic<size_t> next{0}, done{0};
  std::mutex mutex;
  const auto work = [&] {
    for (size_t i; (i = next++) < jobs.size();) {
      const std::string problem = run_job(settings, jobs[i]);
      const std::lock_guard<std::mutex> lock(mutex);
      if (problem.empty())
        std::cout << "[" << ++done << "/" << jobs.size() << "] " << jobs[i].name << ".pfr1\n";
      else
        problems.push_back(jobs[i].name + ": " + problem);
    }
  };
  std::vector<std::thread> pool;
  for (unsigned i = 1; i < threads && i < jobs.size(); i++)
    pool.emplace_back(work);
  work();
  for (std::thread &t : pool)
    t.join();

  std::cout << done << " files in " << settings.folder.string() << "\n";
  for (const std::string &problem : problems)
    std::cerr << "Skipped " << problem << "\n";
  return problems.empty() ? 0 : 1;
}

int command_validate(const Args &args) {
  if (args.files.empty()) {
    std::cerr << "Give at least one .pfr1 file\n";
    return 2;
  }
  int bad = 0;
  for (const std::string &file : args.files) {
    Frame frame;
    PfrHeader h;
    const Status status = read_pfr(file, frame, h);
    std::cout << file << ": " << describe(status);
    if (status == Status::Ok) {
      const Panel *panel = panel_for(h);
      std::cout << ", version " << int(h.version) << ", " << h.width << "x" << h.height
                << (h.mode == ColorMode::SixColor ? ", 6 colors" : ", black and white") << ", rotation " << int(h.rotation)
                << (panel ? std::string(", for ") + panel->id : ", no matching panel");
    }
    std::cout << "\n";
    bad += status != Status::Ok;
  }
  return bad ? 1 : 0;
}

int command_preview(const Args &args) {
  const std::string output = args.get("output", "");
  if (args.files.size() != 1 || output.empty()) {
    std::cerr << "Usage: photoframe preview FILE.pfr1 --output FILE.png\n";
    return 2;
  }
  Frame frame;
  PfrHeader header;
  const Status status = read_pfr(args.files[0], frame, header);
  if (status != Status::Ok) {
    std::cerr << args.files[0] << ": " << describe(status) << "\n";
    return 1;
  }
  const Panel generic = {"", "", header.width, header.height, 128, header.mode,
                         header.mode == ColorMode::SixColor ? &kIdealSixColor : &kIdealBlackWhite, nullptr};
  if (!write_png(output, frame, generic, header.rotation)) {
    std::cerr << "Cannot write " << output << "\n";
    return 1;
  }
  return 0;
}
