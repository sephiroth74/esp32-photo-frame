#!/usr/bin/env python3
"""Genera i testi del display da en.json e it.json.

Si ferma se in una lingua manca un testo o un segnaposto. Uso:
  generate.py --check
  generate.py --cpp CARTELLA --locale it [--locale en]   # nel firmware entra solo la lingua richiesta
"""
import argparse
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
LOCALES = ("en", "it")


def flatten(node, prefix=""):
    for key, value in node.items():
        if isinstance(value, dict):
            yield from flatten(value, f"{prefix}{key}/")
        else:
            yield f"{prefix}{key}", value


def load():
    texts = {code: dict(flatten(json.loads((HERE / f"{code}.json").read_text("utf-8")))) for code in LOCALES}
    problems = []
    reference = texts[LOCALES[0]]
    for code in LOCALES[1:]:
        problems += [f"{code}.json: manca '{k}'" for k in reference if k not in texts[code]]
        problems += [f"{LOCALES[0]}.json: manca '{k}'" for k in texts[code] if k not in reference]
    for key in reference:
        fields = {code: sorted(re.findall(r"\{(\w+)\}", texts[code].get(key, ""))) for code in LOCALES if key in texts[code]}
        if len({tuple(v) for v in fields.values()}) > 1:
            problems.append(f"'{key}': segnaposto diversi {fields}")
        problems += [f"{code}.json: '{key}' è vuoto" for code in fields if not texts[code][key].strip()]
    if problems:
        sys.exit("Testi non validi:\n  " + "\n  ".join(problems))
    return texts


def write_if_changed(path, content):
    if not path.exists() or path.read_text("utf-8") != content:
        path.write_text(content, "utf-8")


def write_cpp(texts, folder, locales):
    folder.mkdir(parents=True, exist_ok=True)
    keys = [k for k in texts[LOCALES[0]] if k.startswith("display/")]
    names = [re.sub(r"[^a-z0-9]+", "_", k.removeprefix("display/")) for k in keys]
    note = "// Generato da i18n/generate.py: non modificare.\n"
    write_if_changed(
        folder / "pf_strings.h",
        note + "#pragma once\n#include <cstdint>\n\nnamespace pf {\n\nenum class Text : uint8_t {\n"
        + "".join(f"  {n},\n" for n in names)
        + "};\nconstexpr int kTextCount = " + str(len(names)) + ";\n\n"
        + "// Testi di una lingua, nullptr se non è stata inclusa nella compilazione.\n"
        + "const char *const *texts_for(const char *locale);\n// Prima lingua inclusa: nel firmware è l'unica.\n"
        + "const char *default_locale();\n\n} // namespace pf\n",
    )
    body = note + '#include "pf_strings.h"\n#include <cstring>\n\nnamespace pf {\n\n'
    for code in locales:
        body += f"static const char *const k_{code}[] = {{\n"
        body += "".join(f"    {json.dumps(texts[code][k], ensure_ascii=False)},\n" for k in keys) + "};\n\n"
    body += "const char *const *texts_for(const char *locale) {\n"
    body += "".join(f'  if (std::strcmp(locale, "{c}") == 0)\n    return k_{c};\n' for c in locales)
    body += f'  return nullptr;\n}}\n\nconst char *default_locale() {{ return "{locales[0]}"; }}\n\n}} // namespace pf\n'
    write_if_changed(folder / "pf_strings.cpp", body)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true", help="controlla soltanto")
    parser.add_argument("--cpp", type=Path, metavar="CARTELLA")
    parser.add_argument("--locale", action="append", choices=LOCALES)
    args = parser.parse_args()
    texts = load()
    if args.cpp:
        write_cpp(texts, args.cpp, args.locale or list(LOCALES))
    if args.check:
        print(f"ok: {len(texts['en'])} testi in {len(LOCALES)} lingue")


if __name__ == "__main__":
    main()
