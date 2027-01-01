#include "files.h"
#include <algorithm>
#include <atomic>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>

namespace fs = std::filesystem;
using namespace pf;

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

std::vector<fs::path> find_files(const Args &args, bool (*wanted)(const fs::path &), std::vector<std::string> &problems) {
  std::vector<fs::path> files;
  for (const std::string &file : args.files) {
    std::error_code error;
    if (fs::is_directory(file, error)) {
      std::vector<fs::path> inside;
      for (auto it = fs::recursive_directory_iterator(file, fs::directory_options::skip_permission_denied, error);
           it != fs::recursive_directory_iterator(); it.increment(error))
        if (it->path().filename().string()[0] == '.')
          it.disable_recursion_pending();
        else if (it->is_regular_file(error) && wanted(it->path()))
          inside.push_back(it->path());
      std::sort(inside.begin(), inside.end());
      files.insert(files.end(), inside.begin(), inside.end());
    } else if (fs::is_regular_file(file, error)) {
      files.push_back(file);
    } else {
      problems.push_back(file + ": not found");
    }
  }
  return files;
}

const Panel *panel_for(const PfrHeader &header) {
  for (size_t i = 0; const Panel *panel = panel_at(i); i++)
    if (header.fits(*panel))
      return panel;
  return nullptr;
}

Status read_pfr(const std::string &file, Frame &frame, PfrHeader &header, PfrDetails *details) {
  std::ifstream in(file, std::ios::binary);
  PfrReader reader(frame);
  std::vector<char> block(64 * 1024);
  while (in.read(block.data(), std::streamsize(block.size())), in.gcount() > 0)
    if (reader.feed(reinterpret_cast<const uint8_t *>(block.data()), size_t(in.gcount())) != Status::Ok)
      break;
  header = reader.header();
  FileReader again;
  if (details && reader.finish() == Status::Ok && again.open(file.c_str()) == Status::Ok)
    pfr_read_info(again, header, *details);
  return reader.finish();
}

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

unsigned usual_threads() { return std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); } // ~100 MB per 12 MP photo

size_t run_all(size_t count, unsigned threads, std::vector<std::string> &problems, const std::function<std::string(size_t, std::string &)> &job) {
  std::atomic<size_t> next{0};
  size_t done = 0;
  std::mutex mutex;
  const auto work = [&] {
    for (size_t i; (i = next++) < count;) {
      std::string name;
      const std::string problem = job(i, name);
      const std::lock_guard<std::mutex> lock(mutex);
      if (problem.empty())
        std::cout << "[" << ++done << "/" << count << "] " << name << "\n";
      else
        problems.push_back(name + ": " + problem);
    }
  };
  std::vector<std::thread> pool;
  for (unsigned i = 1; i < threads && i < count; i++)
    pool.emplace_back(work);
  work();
  for (std::thread &t : pool)
    t.join();
  return done;
}

int tell(const std::vector<std::string> &problems) {
  for (const std::string &problem : problems)
    std::cerr << "Skipped " << problem << "\n";
  return problems.empty() ? 0 : 1;
}
