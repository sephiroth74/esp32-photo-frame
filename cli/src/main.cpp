#include "commands.h"
#include <iostream>

static const char kUsage[] = R"(Uso: photoframe COMANDO [opzioni]

  convert    Converte foto e cartelle di foto in .pfr1, pronte per la cornice
             FOTO...  --output CARTELLA  --panel ...  --orientation portrait|landscape
             --opposite pair|whole|crop   foto girate nel verso opposto alla cornice: in coppia
                                          (predefinito), intere con i bordi bianchi, ritagliate
             --faces yes|no               non taglia i volti (solo macOS, predefinito yes)
             --dither floyd-steinberg|atkinson|stucki|jarvis|ordered  --strength 0-2
             --palette ideal|measured     colori puri o quelli reali del pannello, se noti
             --brightness 1  --contrast 1  --saturation 1
             --preview yes                salva anche un PNG  --jobs N  foto insieme

  validate   Controlla file .pfr1 (anche quelli della versione 1)
             FILE...

  preview    PNG di un file .pfr1
             FILE  --output FILE.png

  screens    PNG di tutte le schermate della cornice
             --panel GDEP073E01|GDEB0709E01|GDEY075T7  --locale it|en
             --orientation portrait|landscape  --output CARTELLA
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
      std::cerr << "Manca il valore di " << arg << "\n";
      return 2;
    }
  }
  const std::pair<const char *, int (*)(const Args &)> commands[] = {
      {"convert", command_convert}, {"validate", command_validate}, {"preview", command_preview}, {"screens", command_screens}};
  for (const auto &[name, run] : commands)
    if (command == name)
      return run(args);
  std::cerr << kUsage;
  return command.empty() || command == "--help" ? 0 : 2;
}
