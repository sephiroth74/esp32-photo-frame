# ESP32 E-Paper Photo Frame

<p align="center"><img src="assets/render-004.png" height="400" /></p>

<p align="center">
  <img src="assets/render-003.png" height="180" />
  <img src="assets/screenshot-004.jpg" height="180" />
  <img src="assets/screenshot-006.jpg" height="180" />
  <img src="assets/screenshot-003.jpg" height="180" />
</p>

An open-source digital photo frame with a low-power e-paper display and an ESP32-S3 board.

> [!IMPORTANT]
> **This branch is a rewrite in progress: the apps are still missing.** For a complete frame (firmware, desktop and mobile apps, configuration guide), use the [`main` branch](https://github.com/sephiroth74/esp32-photo-frame/tree/main).

## What works today

| Part | Status |
| --- | --- |
| Image engine: crop, resize, dithering, [`.pfr1` files](docs/PFR_FORMAT.md) | Ready: same results on macOS, in WebAssembly and on the ESP32-S3 |
| Frame screens and button behaviour | Ready, simulated on a computer ([description](docs/DEVICE_UX.md)) |
| Command line tool | Ready, tested on macOS |
| Firmware | In progress: shows the photos on the SD card, those on Google Drive, or one or two sent from the phone, on the 7.3" display, JPEG and PNG included, changes them by itself or with the button, sleeps in between and warns when the battery is low. [Settings and hardware files](docs/SETTINGS.md), [speed on the ProS3-D](firmware/src/bench/README.md) |
| Web interface served by the frame | Works on the board: first setup, photos, settings with preview, WiFi and information ([description](docs/WEB_UX.md), [HTTP interface](docs/API.md)) |
| Google Drive | In progress: the frame signs in, shows the photos of a folder and downloads the next ones in advance. [How it works](docs/GOOGLE_DRIVE.md). [Public website](https://sephiroth74.github.io/esp32-photo-frame/), made from `site/`, with the privacy policy |
| Desktop app: macOS first, then Windows and Linux | Not started |

## Displays

| Panel | Size | Resolution | Colors |
| --- | --- | --- | --- |
| GDEP073E01 | 7.3" | 800x480 | 6 |
| GDEB0709E01 | 7.09" | 1200x1600 | 6 |
| GDEY075T7 | 7.5" | 800x480 | Black and white |

The image engine supports all three. The firmware can only drive the 7.3" one so far.

## Command line tool

It converts photos for the frame, checks and previews `.pfr1` files, and draws every screen of the frame as a PNG.

You need CMake, Ninja, a C++20 compiler, and Python 3 with [Pillow](https://python-pillow.org).

```bash
cmake -G Ninja -S cli -B build/cli -DCMAKE_BUILD_TYPE=Release
ninja -C build/cli

build/cli/photoframe convert ~/Pictures/holiday --panel GDEP073E01 --output converted --preview yes
build/cli/photoframe screens --panel GDEP073E01 --locale en --output screens
```

Run `build/cli/photoframe` without arguments to see all the options. `photoframe upgrade FOLDER` updates the `.pfr1` files made by older versions, without changing the picture: see [the format](docs/PFR_FORMAT.md#updating-old-files). HEIC photos and face detection are available on macOS only.

## Hardware

- **Case:** [3D printable model](assets/printables/esp32-photo-frame.3mf)
- **Assembly:** [step-by-step guide](docs/assembly_guide.pdf) with the full list of parts
- **Wiring:** [schematics](docs/pros3d_schematics.pdf) and [KiCad project](assets/pros3d)

| Component | Model |
| --- | --- |
| Board | [Unexpected Maker ProS3-D](https://unexpectedmaker.com/shop.html#!/ProS3-D/p/759221737) (ESP32-S3 with PSRAM) |
| Display | [Good Display GDEP073E01](https://www.good-display.com/blank7.html?productId=533), 7.3", 6 colors |
| Display adapter | [DESPI-C73](https://www.good-display.com/product/522.html) |
| Storage | [Adafruit MicroSD SPI/SDIO](https://learn.adafruit.com/adafruit-microsd-spi-sdio) |
| Battery | 3.7 V LiPo, 5000 mAh or more |

Before you install different firmware on a board, save a copy of what is on it with [`scripts/esp32-backup.sh`](scripts/esp32-backup.sh). The copy can contain WiFi and Google credentials, so keep it private.

## Project structure

- [`core/`](core): image engine, frame screens and button logic, in C++20 without Arduino
- [`cli/`](cli): command line tool
- [`firmware/`](firmware): ESP32-S3 firmware (PlatformIO)
- [`web/`](web): pages served by the frame
- [`i18n/`](i18n): English and Italian texts
- [`docs/`](docs): frame behaviour, file format, assembly guide, schematics
- [`assets/`](assets): case, KiCad project, pictures
- [`scripts/`](scripts): board backup and restore

## Tests

```bash
cmake -G Ninja -S core -B build/core -DCMAKE_BUILD_TYPE=Release
ninja -C build/core
ctest --test-dir build/core --output-on-failure
ctest --test-dir build/cli --output-on-failure
```

## License

[GPL v3](LICENSE)
