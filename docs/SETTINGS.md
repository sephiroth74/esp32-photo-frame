# Settings

There are two files, both in JSON:

| File | Contains | Who changes it | Where it is |
|---|---|---|---|
| **Settings** | photos, times, image, LED | whoever uses the frame, from the phone or the apps | `settings.json`, in the memory of the frame |
| **Hardware** | pins, display, SD slot, limits | whoever builds the firmware | `firmware/boards/`, compiled into the firmware |

The hardware file cannot be changed on the frame: a wrong pin could block it. Some choices, such as the type of memory, are fixed when compiling anyway.

## Settings

The web interface and the apps send and receive this same JSON. These are the default values for the 7.3" panel:

```json
{
  "version": 1,
  "photos": {
    "source": "card",
    "folder": "",
    "order": "random",
    "turned_other_way": "pairs"
  },
  "change": {
    "by_itself": true,
    "every_minutes": 240,
    "night_pause": true,
    "night_from": "23:00",
    "night_to": "07:00"
  },
  "frame": {
    "orientation": "portrait",
    "upside_down": false,
    "led": true,
    "time_zone": ""
  },
  "image": {
    "brightness": 2.2,
    "contrast": 1.6,
    "saturation": 1.2,
    "dithering": "floyd-steinberg",
    "dithering_strength": 1,
    "colors": "pure"
  },
  "on_photo": {
    "problem_icons": true,
    "bar": "none",
    "bar_size": "normal",
    "bar_position": "top",
    "date": false,
    "name": false,
    "text_position": "bottom-left"
  },
  "weather": {
    "city": "",
    "latitude": 0,
    "longitude": 0,
    "unit": "celsius"
  }
}
```

| Setting | Values | Meaning |
|---|---|---|
| `photos.source` | `card`, `internal`, `drive` | Where the photos come from. Only the sources that the frame has are accepted. `internal` = those sent from the phone, which change only when people want: the section `change` does nothing. With an SD card they all stay in its folder `Photo Frame`. Without one the frame only keeps what it shows, one photo or two that share the screen, until others take their place. `folder` does nothing, and without the card neither does `order`. `drive` = the folder chosen on the [Google Drive page](WEB_UX.md#google-drive) |
| `photos.folder` | for example `holidays/sea` | Only the photos in this folder of the SD card and in those inside it. Empty = all |
| `photos.order` | `random`, `name` | Random does not repeat a photo until all have been shown |
| `photos.turned_other_way` | `pairs`, `crop`, `whole` | What to do with a landscape photo on a portrait frame, and the other way round. `whole` leaves white borders, `crop` cuts the sides. `pairs` shows two of them together, and a photo without another one as `whole` does. See [how pairs are made](DEVICE_UX.md#2-photo) |
| `change.by_itself` | `true`, `false` | `false` = the photo changes only with NEXT. The frame then sleeps until it is pressed, so the low battery icon only appears at that moment |
| `change.every_minutes` | 5 to 43200 | Time between two photos |
| `change.night_pause`, `night_from`, `night_to` | `HH:MM` | The photo does not change by itself at night |
| `frame.orientation` | `portrait`, `landscape` | How the frame hangs. `upside_down` turns it by half a turn |
| `frame.led` | `true`, `false` | `false` = always off. Gestures work all the same |
| `frame.time_zone` | for example `CET-1CEST,M3.5.0,M10.5.0/3` | For the night pause and the time in the status bar, in the format of the `TZ` variable of Unix. The phone writes it. Empty = UTC |
| `image.brightness`, `contrast` | 0.2 to 5, 1 = unchanged | Starting point for the photos that the frame converts |
| `image.saturation` | 0 to 3, 1 = unchanged | As above |
| `image.dithering` | `floyd-steinberg`, `atkinson`, `stucki`, `jarvis`, `ordered` | How the six inks are mixed |
| `image.dithering_strength` | 0 to 1 | |
| `image.colors` | `pure`, `real` | Colors used to choose the inks: ideal, or those measured on the panel, if known |
| `on_photo.problem_icons`, `date`, `name` | `true`, `false` | What is drawn over the photo. Date and name: [where they come from](DEVICE_UX.md#2-photo) |
| `on_photo.bar` | `none`, `status`, `day` | The status bar, or the bar with [the day and the weather](DEVICE_UX.md#the-day-and-the-weather) |
| `on_photo.bar_size` | `normal`, `small` | 8 or 5 millimetres. Only for the status bar: the other one is always 16 |
| `on_photo.bar_position` | `top`, `bottom` | Where the bar is. The status bar covers the photo, the other one has its own room |
| `on_photo.text_position` | `bottom-left`, `bottom-center`, `bottom-right`, `top-left`, `top-center`, `top-right` | Where date and name are written. In a pair, in each half |
| `weather.city` | a name | For people: what counts is the position. Empty = the bar only shows the day |
| `weather.latitude`, `longitude` | -90 to 90, -180 to 180 | Rounded to two decimals, about one kilometre: the weather service does not need to know more |
| `weather.unit` | `celsius`, `fahrenheit` | For the temperatures on the display |

Rules, checked in [`core/tests/test_settings.cpp`](../core/tests/test_settings.cpp):

- **A single value can be sent**, for example `{"frame": {"led": false}}`: the others stay as they are.
- **A value that makes no sense is refused**, together with its name, and the current one stays. The good values next to it are used.
- **Adjustments of a single photo** are not here: they are small files in the hidden folder `.photoframe` of the card, and stay with that photo. So are the pairs chosen by people.
- **Unknown names are ignored:** they may come from a newer version.
- **The old names** `on_photo.status_bar`, `status_bar_size` and `status_bar_position` are still read, so that a file of the first versions keeps its bar. They are no longer written.
- **If the power goes out while saving**, the previous settings remain.
- **Missing or damaged file:** the frame starts from the default values.
- **WiFi passwords and the Google sign-in are not in this file**, so it can be copied and shared.

Not all of them have an effect yet: the firmware is being written.

## Hardware

One file for each combination of board and panel. `custom_hardware` in `firmware/platformio.ini` chooses it. This is [`pros3d-gdep073e01.json`](../firmware/boards/pros3d-gdep073e01.json):

| Section | Required | Values |
|---|---|---|
| `name` | yes | Description |
| `button` | yes | `pin`: NEXT, to ground. From 0 to 21, because it has to wake the board up |
| `display` | yes | `panel`: id from `core/src/panel.cpp`. `power`: switches on the regulator of the display. `busy`, `reset`, `dc`, `cs`, `sck`, `mosi` |
| `led` | no | RGB LED of type WS2812: `pin`, and `power`, which switches on its regulator. It can be the same as the display |
| `card` | no | SD slot: `clk`, `cmd`, `d0`, `d3`. On cards used over SPI they are SCK, MOSI, MISO and CS |
| `usb` | no | `pin`: high when the cable is plugged in. Without it the frame always behaves as if it were on battery: it sleeps after every change |
| `battery` | no | `sensor`: only `MAX17048` for now. `sda`, `scl`: its I2C pins. Without this section the charge is unknown and the battery is treated as charged: no icon and no warning |
| `photos` | no | Limits of the photos converted by the board: `most_megabytes`, `most_megapixels`. Without this section the frame only shows `.pfr1` files |

A section that is missing means that the frame does not have that part: without `card`, the SD card cannot be chosen as a source.

The build stops if a pin does not exist, is used twice (only the display and the LED can share their `power`), or is taken by the flash, the memory or the USB port.
