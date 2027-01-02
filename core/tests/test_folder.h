// A folder on the disk of the computer, deleted at the end.
#pragma once
#include "test_util.h"
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <utime.h>

// Everything inside a folder, folders after their content.
inline void walk(const std::string &path, std::vector<std::string> &found) {
  DIR *folder = opendir(path.c_str());
  if (!folder)
    return;
  while (const dirent *entry = readdir(folder)) {
    const std::string name = entry->d_name;
    if (name == "." || name == "..")
      continue;
    walk(path + "/" + name, found);
    found.push_back(path + "/" + name);
  }
  closedir(folder);
}

struct Folder {
  std::string root;
  Folder() {
    char name[] = "/tmp/photoframe-test-XXXXXX";
    root = mkdtemp(name);
  }
  ~Folder() {
    std::vector<std::string> all;
    walk(root, all);
    all.push_back(root);
    for (const std::string &each : all)
      if (std::remove(each.c_str()) != 0)
        std::printf("  %s is still there\n", each.c_str());
  }
  std::string path(const std::string &name) const { return root + "/" + name; }
  void write(const std::string &name, const std::vector<uint8_t> &data, long time = 1700000000) const {
    for (size_t slash = name.find('/'); slash != std::string::npos; slash = name.find('/', slash + 1))
      mkdir(path(name.substr(0, slash)).c_str(), 0777);
    if (FILE *f = std::fopen(path(name).c_str(), "wb")) {
      std::fwrite(data.data(), 1, data.size(), f);
      std::fclose(f);
    }
    const utimbuf times = {time, time};
    utime(path(name).c_str(), &times);
  }
  // Files in the copies, with their path.
  std::vector<std::string> copies(const std::string &extension) const {
    std::vector<std::string> all, found;
    walk(root + "/.photoframe", all);
    for (const std::string &each : all)
      if (each.size() >= extension.size() && each.compare(each.size() - extension.size(), extension.size(), extension) == 0)
        found.push_back(each);
    return found;
  }
};
