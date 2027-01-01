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

A 50 MP photo (8160x6144, 7.5 MB) takes 22 s and 0.5 MB on the 7.3" panel, 36 s and 1.4 MB on the 7.09" one.

Progressive JPEGs, like those sent by WhatsApp, must stay in memory until the end of the file. Measured with `convert` in [the display test](../display_test/main.cpp), at full panel size:

| Progressive photo | 7.3" (800x480) | 7.09" (1200x1600) |
| --- | --- | --- |
| 1200x1600 | 2.1 s, 1.7 MB | 8.3 s, 7.0 MB |
| 1500x2000 to 1532x2048 | 3.3 to 3.6 s, 2.5 to 2.8 MB | 11.1 to 11.6 s, 6.9 to 7.4 MB |

- Memory includes the frame. The results are identical to those made on a computer.
- On the 7.09" panel the larger portrait photos would need up to 8.9 MB: the decoder keeps less detail until they fit. Only 0.4 MB of PSRAM is left, so nothing else can use it meanwhile.

PNG files are read from top to bottom like plain JPEGs. Measured in the same way:

| PNG | 7.3" (800x480) | 7.09" (1200x1600) |
| --- | --- | --- |
| Photo, 1532x1021, 1.1 MB | 3.4 s, 0.4 MB | 9.1 s, 1.2 MB |
| The size of a phone screen, 1080x2400, 1.8 MB | 5.7 s, 0.4 MB | 10.9 s, 1.2 MB |
| Photo, 4080x3064, 6.5 MB | 16.1 s, 0.4 MB | 28.8 s, 1.3 MB |

Reading them from the card takes some more time. The results are identical to those made on a computer.

| Reading files from the SD card | Speed | A 3.3 MB photo |
| --- | --- | --- |
| **SDMMC, one data line** | **1.2 MB/s** | 2.7 s |
| SPI, Arduino driver, 20 or 40 MHz | 0.8 MB/s | 4.0 s |
| SPI, Espressif driver, 20 MHz | 0.6 MB/s | 5.0 s |

- All three use the same wires. Speeds come from one card; the time for a photo is calculated from them.
- **A card used over SPI must lose power before it answers over SDMMC.** To measure SDMMC again, disconnect both USB and battery first: this program ends with the SPI tests.
- Consecutive sectors, without files, reach 1.7 MB/s over SPI.

Photos found on the card, measured with [the card test](../card_test/main.cpp) on the 7.3" panel. The card holds 786 photos, and is read over SDMMC at 40 MHz: large files reach about 3 MB/s.

| From the card to the photo ready, saving the copy | Time |
| --- | --- |
| Sent by WhatsApp, 1 to 3 MP | 2.6 to 4.3 s |
| 12 MP | 7 to 9 s |
| 36 MP, 13 MB | 33 s |
| 50 MP, 7 to 10 MB | 25 to 27 s |
| **Any of them, already converted** | **0.45 s** |

- About 0.3 s of these are spent looking for the next photo.
- Starting the card takes 50 ms.

## What the firmware should do

- **Convert each photo once** and keep the `.pfr1` file.
- **Decode the JPEG at half size** when the photo is at least twice as large as the area to fill. A 12 MP photo qualifies on the 7.3" panel, not on the 7.09" one.
- **Skip photos beyond the limits of the board**, set in the [hardware file](../../../docs/SETTINGS.md#hardware). Where memory is too small, leaving out its section `photos` also leaves the decoders out of the firmware.
- **Read the SD card over SDMMC**, and fall back to SPI if the card does not answer, for example after using another firmware.
- **Put blocks up to 64 KB in internal memory.** This is more than twice as fast as using only PSRAM on the 7.3" panel. It takes up to 187 KB of internal memory, so convert with the WiFi off.
