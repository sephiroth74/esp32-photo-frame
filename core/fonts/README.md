# Display fonts

The font is chosen at compile time. The firmware only contains the chosen one, already converted for the panel: about 25 KB for the 7.3" and 80 KB for the 7.09".

| Name | Style | License |
|---|---|---|
| `ubuntu` (default) | Sans serif, soft | UFL 1.0 |
| `atkinson` | Sans serif, designed for low vision. Small notes are easier to read | OFL 1.1 |
| `lora` | Serif, more classic | OFL 1.1 |

## Try one on a computer

```bash
cmake -S cli -B build -DPF_FONT=lora && cmake --build build
build/photoframe screens --output screens
```

## Add your own

Create a folder in here, or give `PF_FONT` the absolute path of any folder:

- `regular.ttf` (or `.otf`) for texts
- `bold.ttf` for titles and code. If it is missing, `regular` is used, semi-bold if the font is variable
- the license file, if the folder stays in the repo

The conversion adapts the sizes: a font wider than Ubuntu is reduced just enough to keep the same layout of the screens. The build stops if characters used in the texts are missing.

The Python used for the build needs Pillow: `python3 -m pip install pillow`.
