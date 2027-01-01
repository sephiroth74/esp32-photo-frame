#include "commands.h"
#include <iostream>

static const char kUsage[] = R"(Usage: photoframe COMMAND [options]

  convert    Converts photos and folders of photos to .pfr1, ready for the frame
             PHOTO...  --output FOLDER  --panel ...  --orientation portrait|landscape
             --opposite pair|whole|crop   photos turned the other way from the frame: in pairs
                                          (default), whole with white borders, cropped
             --faces yes|no               does not cut off faces (macOS only, default yes)
             --dither floyd-steinberg|atkinson|stucki|jarvis|ordered  --strength 0-2
             --palette ideal|measured     pure colors, or the real ones of the panel if known
             --brightness 0-4  --contrast 0-4  --saturation 0-4
                                          1 leaves the photo as it is; without these options
                                          the values suggested for the panel are used
             --preview yes                also saves a PNG  --jobs N  photos at the same time

  validate   Checks .pfr1 files (version 1 too)
             FILE...

  upgrade    Updates .pfr1 files made by older versions, in place: same image, half the space,
             with name, date and thumbnail. Files already up to date do not change
             FILE|FOLDER...  --write no   only says what it would do
             --drawn look|date|none       is the date already written on the photos? By default it
                                          looks for the one that the old app wrote

  preview    PNG of a .pfr1 file
             FILE  --output FILE.png

  screens    PNG of every screen of the frame
             --panel GDEP073E01|GDEB0709E01|GDEY075T7  --locale en|it
             --orientation portrait|landscape  --output FOLDER
)";

int main(int argc, char **argv) {
  const std::string command = argc > 1 ? argv[1] : "";
  Args args;
  for (int i = 2; i < argc; i++) {
    const std::string arg = argv[i];
    if (arg == "--help") {
      std::cout << kUsage;
      return 0;
    }
    if (arg.rfind("--", 0) != 0) {
      args.files.push_back(arg);
    } else if (i + 1 < argc) {
      args.options[arg.substr(2)] = argv[++i];
    } else {
      std::cerr << "Missing value for " << arg << "\n";
      return 2;
    }
  }
  const std::pair<const char *, int (*)(const Args &)> commands[] = {
      {"convert", command_convert}, {"validate", command_validate}, {"preview", command_preview}, {"upgrade", command_upgrade}, {"screens", command_screens}};
  for (const auto &[name, run] : commands)
    if (command == name)
      return run(args);
  std::cerr << kUsage;
  return command.empty() || command == "--help" ? 0 : 2;
}
