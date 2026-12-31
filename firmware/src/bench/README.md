# Speed on the ProS3-D

This program measures how long the board takes to convert a photo, how much memory it needs, and whether the result is the same as on a computer. It does not use the display and only reads from the SD card.

From `firmware/`:

```bash
pio run -e pros3d_bench -t upload   # replaces the firmware on the board
pio device monitor                  # the report is repeated every 15 seconds
```

## Results

Measured on 31 December 2026: ESP32-S3 at 240 MHz, 8 MB of PSRAM, Floyd-Steinberg, portrait, one core.

| From a 12 MP photo (4000x3000) | 7.3" (800x480) | 7.09" (1200x1600) |
| --- | --- | --- |
| Resizing and dithering | 3.4 s | 15.1 s |
| The same, with a 3.3 MB JPEG to decode | 10.5 s | 21.9 s |
| The same, decoding the JPEG at half size | **6.4 s** | not used |
| Memory for the conversion | 340 KB | 1.2 MB |

- All 15 reference images are identical to those made on a computer.
- The 7.09" times come from the ProS3-D too: the board made for that panel has not been measured yet.
- Drawing the Connect screen takes 88 ms.

| Reading files from the SD card | Speed | A 3.3 MB photo |
| --- | --- | --- |
| **SDMMC, one data line** | **1.2 MB/s** | 2.7 s |
| SPI, Arduino driver, 20 or 40 MHz | 0.8 MB/s | 4.0 s |
| SPI, Espressif driver, 20 MHz | 0.6 MB/s | 5.0 s |

- All three use the same wires. Speeds come from one card; the time for a photo is calculated from them.
- **A card used over SPI must lose power before it answers over SDMMC.** To measure SDMMC again, disconnect both USB and battery first: this program ends with the SPI tests.
- Consecutive sectors, without files, reach 1.7 MB/s over SPI.

## What the firmware should do

- **Convert each photo once** and keep the `.pfr1` file.
- **Decode the JPEG at half size** when the photo is at least twice as large as the area to fill. A 12 MP photo qualifies on the 7.3" panel, not on the 7.09" one.
- **Read the SD card over SDMMC**, and fall back to SPI if the card does not answer, for example after using another firmware.
- **Put blocks up to 64 KB in internal memory.** This is more than twice as fast as using only PSRAM on the 7.3" panel. It takes up to 187 KB of internal memory, so convert with the WiFi off.
