#pragma once
#include "photoframe/render.h"
#include <cmath>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

// Opzioni nella forma --nome valore, più gli argomenti senza nome.
struct Args {
  std::map<std::string, std::string> options;
  std::vector<std::string> files;
  std::string get(const std::string &name, const std::string &fallback) const {
    const auto it = options.find(name);
    return it == options.end() ? fallback : it->second;
  }
};

// Tre modi di mostrare una foto girata nel verso opposto alla cornice.
enum class Fit { Crop, Whole, Pair };

int command_convert(const Args &args);
int command_validate(const Args &args);
int command_preview(const Args &args);
int command_screens(const Args &args);

// PNG di un frame, girato come lo vede chi guarda la cornice.
bool write_png(const std::filesystem::path &file, const pf::Frame &frame, const pf::Panel &panel, uint8_t rotation);
