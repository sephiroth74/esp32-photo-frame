// Commands convert, validate and preview.
#include "commands.h"
#include "files.h"
#include "photo.h"
#include "photoframe/small.h"
#include <algorithm>
#include <iostream>
#include <set>

namespace fs = std::filesystem;
using namespace pf;

namespace {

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
  jobs = count >= 1 ? unsigned(count) : usual_threads();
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

std::string run_job(const Settings &s, const Job &job) {
  Frame frame;
  if (frame.create(*s.panel) != Status::Ok)
    return describe(Status::OutOfMemory);
  PfrDetails details;
  for (size_t i = 0; i < job.photos.size(); i++) {
    Photo photo;
    if (!load_photo(job.photos[i], s.faces, photo))
      return job.photos[i].filename().string() + " cannot be opened";
    const std::string file = job.photos[i].filename().string();
    details.add(file.c_str(), label_for(file.c_str(), photo.taken).taken);
    RenderOptions options = s.render;
    options.exif = photo.exif;
    options.focus = photo.faces;
    if (job.photos.size() == 2)
      options.dest = pair_slot(s.view, int(i), pair_gap(*s.panel));
    else
      options.whole_if_turned = s.opposite != Fit::Crop;
    Renderer renderer;
    const Status status = renderer.begin(*s.panel, photo.stored, options, frame);
    if (status != Status::Ok)
      return describe(status);
    for (int y = 0; y < photo.stored.h; y++)
      renderer.push(&photo.rgb[size_t(y) * photo.stored.w * 3]);
  }
  Buffer<uint8_t> file;
  JpegWriter small;
  if (shrink_frame(frame, s.rotation, *s.panel, small) != Status::Ok ||
      !pfr_encode(frame, pfr_header_for(frame, s.rotation), file, details, {small.data(), small.bytes()}))
    return describe(Status::OutOfMemory);
  if (!write_file(s.folder / (job.name + ".pfr1"), file) ||
      (s.preview && !write_png(s.folder / (job.name + ".png"), frame, *s.panel, s.rotation)))
    return "cannot write to " + s.folder.string();
  return "";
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
  const std::vector<Job> jobs = plan(settings, find_files(args, is_photo, problems), problems);
  const size_t done = run_all(jobs.size(), threads, problems, [&](size_t i, std::string &name) {
    name = jobs[i].name + ".pfr1";
    return run_job(settings, jobs[i]);
  });
  std::cout << done << " files in " << settings.folder.string() << "\n";
  return tell(problems);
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
    PfrDetails details;
    Status status = read_pfr(file, frame, h, &details);
    std::error_code error;
    if (status == Status::Ok && fs::file_size(file, error) < h.file_size() + h.details_len + h.thumbnail_len)
      status = Status::Truncated; // the photo is whole, what follows is not
    std::cout << file << ": " << describe(status);
    if (status == Status::Ok) {
      const Panel *panel = panel_for(h);
      std::cout << ", version " << int(h.version) << ", " << h.width << "x" << h.height
                << (h.mode == ColorMode::SixColor ? ", 6 colors" : ", black and white") << ", rotation " << int(h.rotation)
                << (panel ? std::string(", for ") + panel->id : ", no matching panel");
      for (int i = 0; i < details.count; i++) {
        const PfrDetails::Photo &photo = details.photos[i];
        char day[16] = "";
        if (photo.taken.year)
          std::snprintf(day, sizeof(day), " %04d-%02d-%02d", photo.taken.year % 10000, photo.taken.month % 100, photo.taken.day % 100);
        std::cout << (i ? " and " : ", from ") << photo.file << day;
      }
      if (h.drawn)
        std::cout << ", " << (h.drawn & kDateDrawn ? "date" : "") << (h.drawn == (kDateDrawn | kNameDrawn) ? " and " : "")
                  << (h.drawn & kNameDrawn ? "name" : "") << " already on it";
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
