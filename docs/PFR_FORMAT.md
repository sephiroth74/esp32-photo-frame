# `.pfr1` format

A `.pfr1` file holds a single photo, already converted for a specific panel: size, colors and pixel order are the ones the panel expects. The frame copies it to the display without processing it.

There are two versions with the same extension. **Only version 2 is written; version 1 can still be read.** The reference code is in [`core/src/pfr.cpp`](../core/src/pfr.cpp), the tests in [`core/tests/test_pfr.cpp`](../core/tests/test_pfr.cpp).

## Structure

| Part | Version 2 | Version 1 |
|---|---|---|
| Header | 32 bytes | 21 bytes |
| Pixels | 4 bits per pixel in color, 1 bit in black and white | 1 byte per pixel |
| CRC32 of the pixels | 4 bytes | 4 bytes |
| [Details](#details): original name and date | optional | |
| [Thumbnail](#thumbnail) | optional | |

All numbers are little-endian. File sizes, without details and thumbnail:

| Panel | Version 2 | Version 1 |
|---|---|---|
| 800x480, 6 colors | 192,036 bytes | 384,025 bytes |
| 1200x1600, 6 colors | 960,036 bytes | never used |
| 800x480, black and white | 48,036 bytes | 384,025 bytes |

## Header

The first 17 bytes are the same in both versions.

| Offset | Bytes | Field | Values |
|---|---|---|---|
| 0 | 4 | Signature | `0x50465231`. The file contains `31 52 46 50` |
| 4 | 1 | Version | 1 or 2 |
| 5 | 2 | Header length | 21 or 32, depending on the version |
| 7 | 2 | Width | in pixels, in the panel's native order |
| 9 | 2 | Height | as above |
| 11 | 1 | Rotation | 0 to 3, see below |
| 12 | 1 | Colors | 0 = black and white, 1 = 6 colors |
| 13 | 4 | Pixel data length | in bytes |

**Version 1:** byte 17 starts the CRC32 of the first 17 bytes, followed by the pixels.

**Version 2:**

| Offset | Bytes | Field | Values |
|---|---|---|---|
| 17 | 1 | Pixel format | 0 = 1 bit, 1 = 4 bits. Must match the Colors field |
| 18 | 1 | Already drawn | which texts are already part of the image: 1 = date, 2 = name, 3 = both. The other bits are reserved |
| 19 | 4 | Origin | fingerprint of the photo and of the settings it was converted with; 0 = unknown |
| 23 | 2 | Details length | bytes after the CRC32 of the pixels; 0 = there are none |
| 25 | 2 | Thumbnail length | bytes after the details; 0 = there is none |
| 27 | 1 | Reserved | written as 0, ignored by readers |
| 28 | 4 | Header CRC32 | computed on bytes 0 to 27 |

Example, an 800x480 file with 6 colors:

```
31 52 46 50  02  20 00  20 03  e0 01  00  01  00 ee 02 00  01  00  00 00 00 00 00 00 00 00 00  1a 5a 2b a3
signature    v2  32     800    480    rot col 192000       fmt drw origin      det.  thumb  r  CRC32
```

The origin tells the frame whether a copy it converted by itself is still up to date. Other programs can write 0 and ignore it.

## Details

What the frame writes over the photo, if people want it: when it was taken and its name. Without this block it can only use the name of the `.pfr1` file, where it looks for a date such as `20250814`.

| Bytes | Field |
|---|---|
| 1 | How many photos: 1, or 2 for a pair, in the order in which they appear |
| | For each photo: |
| 2 | Year it was taken, 0 = unknown |
| 1 | Month |
| 1 | Day |
| 1 | Length of the name |
| up to 255 | Original file name in UTF-8, without folders, and with its extension if it is known |
| | At the end: |
| 4 | CRC32 of the block up to here |

If the block is damaged the photo is still good: readers ignore the block.

**Whoever draws the date or the name on the image must set the bits of byte 18**, otherwise the frame writes them a second time. Version 1 files cannot tell.

## Thumbnail

A small JPEG of the same picture, 160 pixels on the shortest side and at most 64 KB, for the lists of photos: reading 200 KB for every square of a list would take too long. It has the colors that the inks have on a white wall. Its pixels are in the scan order of the panel like those of the photo, with an EXIF orientation that turns them upright.

It is at the end of the file, without a CRC: a damaged thumbnail does not change the photo. Programs that do not write it put 0 in the header, and whoever needs one makes it from the photo.

## Rotation

Pixels are always in the scan order of the panel, so showing the photo needs no rotation. This field tells how the frame is turned for the viewer, in quarter turns and with the convention of Adafruit GFX `setRotation()`. It is used to draw texts and icons the right way up and to preview the photo on a computer.

## Pixels

Rows go from top to bottom, pixels from left to right. In version 2 every row starts on a new byte.

- **6 colors, version 2:** two pixels per byte, the first one in the high 4 bits.
- **Black and white, version 2:** eight pixels per byte, the first one in the highest bit. 1 = white.
- **Version 1:** one pixel per byte, in black and white too.

| Color | Version 2 | Version 1 |
|---|---|---|
| Black | 0 | `0x00` |
| White | 1 | `0xFF` |
| Yellow | 2 | `0xFC` |
| Red | 3 | `0xE0` |
| Blue | 5 | `0x03` |
| Green | 6 | `0x1C` |

The version 2 codes are the ones Spectra 6 panels receive as they are. Any other value is invalid.

## CRC32

It is the common one used by zlib, PNG and ZIP (`zlib.crc32` in Python). The text `123456789` gives `0xCBF43926`. The final CRC covers all the pixels, without the header.

## Checks when reading

A file is rejected if:

- the signature, the version or the header length is not the expected one;
- one of the two CRCs does not match;
- the pixel data length does not match size and colors;
- the rotation is greater than 3 or a pixel has an invalid value;
- the file ends too early;
- size or colors are not those of the connected panel. The frame makes this check, the preview does not.

Extra bytes after the end are ignored: programs that do not know details and thumbnail can open these files anyway. Check the header before using its size to allocate memory.

To check a file on a computer:

```bash
photoframe validate photo.pfr1
photoframe preview photo.pfr1 --output photo.png
```

## Updating old files

```bash
photoframe upgrade /Volumes/CARD/images --write no   # only says what it would do
photoframe upgrade /Volumes/CARD/images              # folders are read with their subfolders
```

Files of version 1, and those without name or thumbnail, are replaced by new ones with **the same image, dot by dot**. They take about half the space. Each file is read again before it takes the place of the old one, and keeps its date.

- The name is the one of the file, without the code that the old app added: `IMG_20240528_104722_9d0dc237.pfr1` becomes `IMG_20240528_104722`. So do the older names, such as `6c_IMG_20240528_104722_9d0dc237__portrait.pfr1`.
- Files with two photos, such as `combined_6c_IMG_20240528_104722_Sea_9d0dc237.pfr1`, get two names and two dates.
- The date is the one in the name. Otherwise it is the one the old app could write on the photo, in white at the bottom right: the tool recognises the shapes of its digits. In files with two photos it can be recognised but not read.
- When that date is on the photo, byte 18 says so and the frame does not write it again. `--drawn date` and `--drawn none` decide it for all the given files, without looking.
