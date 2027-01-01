// What the commands share: finding, reading and writing files, many at the same time.
#pragma once
#include "commands.h"
#include "photoframe/pfr.h"
#include <functional>

const char *describe(pf::Status status);

// All the given files, and those wanted inside the given folders and their subfolders, sorted by name. Hidden ones are skipped.
std::vector<std::filesystem::path> find_files(const Args &args, bool (*wanted)(const std::filesystem::path &), std::vector<std::string> &problems);

// Panel with the size and colors of a file; nullptr if none matches.
const pf::Panel *panel_for(const pf::PfrHeader &header);
pf::Status read_pfr(const std::string &file, pf::Frame &frame, pf::PfrHeader &header, pf::PfrDetails *details = nullptr);

// A temporary file first, then the final name: an interruption leaves no half-written files.
bool write_file(const std::filesystem::path &file, const pf::Buffer<uint8_t> &data);

unsigned usual_threads();
// Runs job(index, name) for every index: it says what it worked on, and what went wrong. How many went well.
size_t run_all(size_t count, unsigned threads, std::vector<std::string> &problems, const std::function<std::string(size_t, std::string &)> &job);
int tell(const std::vector<std::string> &problems); // exit code
