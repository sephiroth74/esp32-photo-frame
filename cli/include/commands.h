#pragma once
#include "photoframe/render.h"
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Options in the form --name value, plus the unnamed arguments.
struct Args {
  std::map<std::string, std::string> options;
  std::vector<std::string> files;
  std::string get(const std::string &name, const std::string &fallback) const {
    const auto it = options.find(name);
    return it == options.end() ? fallback : it->second;
  }
};

// Three ways to show a photo turned the other way from the frame.
enum class Fit { Crop, Whole, Pair };

int command_convert(const Args &args);
int command_validate(const Args &args);
int command_preview(const Args &args);
int command_upgrade(const Args &args);
int command_screens(const Args &args);

// PNG of a frame, turned as the viewer of the frame sees it.
bool write_png(const std::filesystem::path &file, const pf::Frame &frame, const pf::Panel &panel, uint8_t rotation);
