# HTTP interface of the frame

What the [web pages](WEB_UX.md) ask the frame, and what an app can ask too. The server is `firmware/src/network/web.cpp`; the JSON is written and read by `core/src/app/web_api.cpp`, tested in `core/tests/test_web.cpp`.

Everything is under `http://<address>/api/v1/`, in JSON. Any other path answers with the page. The address is the one on the Connect screen: a number, or `photoframe-a7.local`, where the last two characters differ for every frame. On the network created by the frame it is always `192.0.2.1`. The frame has no IPv6 address, and says so to those who look for it: otherwise computers wait five seconds at every request.

## Who can ask

- **From the network created by the frame:** everyone. Its password is on the display.
- **From the home WiFi:** whoever has entered the code that is on the display. `login` answers with the cookie `session`, valid until the full reset or until eight other phones have signed in. Without it, the answer is `401`, except for `status` and `login`.
- **The code** has six digits and is only valid while it is on the display. After five mistakes no code is accepted for one minute.
- **Header `X-Photo-Frame`:** needed in every request that is not a GET, otherwise the answer is `400`. Other sites cannot add it, so a page open on the same phone cannot command the frame. `1` means that a person did something: the frame stays awake for another 10 minutes. With any other value, such as `quiet`, the page is only looking.
- **Header `Host`:** if it is not one of the addresses of the frame, the answer is a redirect to the right one. This is also what makes the page open by itself when a phone joins the network of the frame.

The frame cannot use https: anyone who can record the traffic of the same network can read it.

## Requests

| Request | Body | Answer |
|---|---|---|
| `GET status` | | [See below](#status) |
| `POST login` | `{"code":"482913"}` | `200` and the cookie. `403 {"left":4}` = wrong, and attempts left. `429 {"blocked":60}` = seconds to wait |
| `PATCH settings` | Only the [settings](SETTINGS.md) to change | `{"refused":"","settings":{…}}`: the first value that was refused, such as `change.every_minutes`, and all the settings as they are now |
| `GET photo` | | The picture on the display, as a [`.pfr1` file](PFR_FORMAT.md), without the texts. `404` if there is none |
| `POST photo/redraw` | | Draws the current photo again, with the settings as they are now |
| `POST photo/next` | | The following photo |
| `POST photo/show` | `{"path":"2025/sea.jpg"}` | That photo. The turn of the others does not change |
| `GET photos` | | [The list](#photos) |
| `POST photos?name=sea.jpg&own={…}` | The file | `{"path":"Photo Frame/sea.jpg"}`: where it was written. `own` is optional: [what was adjusted](#one-photo) before sending it, percent-encoded. The whole address is at most 512 characters. `415` = not a photo that the frame can show, `507` = the card is full |
| `POST photos/delete` | `{"photos":["2025/sea.jpg"]}` | `{"failed":0}`: how many are still there. At most 16 KB |
| `GET photos/thumbnail`, `GET photos/view` | | [A photo in small](#one-photo) |
| `GET photos/own`, `PATCH photos/own` | Only the values to change | [What was adjusted](#one-photo) for that photo alone |
| `POST photos/together` | `{"photos":["2025/sea.jpg","2026/Lake.jpg"]}` | From now on they share the screen, the first one above or on the left. With only one, that photo is on its own again. `409` = one of them is already prepared, or neither is turned the other way from the frame |
| `POST photos/sizes` | `{"photos":["2025/sea.jpg","x.jpg"]}` | `[[4000,3000],null]`: width and height as people see them. `null` = it cannot be opened. Up to 50 photos, and maybe fewer answers than questions |
| `GET photos/example` | | A photo that the settings can change, [in small](#photos-for-the-preview) |
| `GET folders` | | `["2025","2025/sea"]`: the folders of the card, at most 100. `503` = the frame is using the card, ask again in a while |
| `GET details` | | [What helps](#details) whoever assists with the frame |
| `POST clock` | `{"time":1798800000}` | Seconds since 1970. Ignored if the frame already knows the time from the internet |
| `GET networks` | | `[{"name":"Home","bars":3,"open":false}]`, the strongest first. With `?again` it searches again, which takes a few seconds |
| `POST wifi` | `{"network":"Home","password":"…"}` | `202`, and it starts trying. `409` = it is already trying another one. Without `password`, or with an empty one, the network is open |
| `GET wifi` | | `{"state":"trying","network":"Home"}`. The states are below |
| `POST wifi/without` | | From now on the frame is used without home WiFi, and creates its own network when needed |
| `POST setup` | `{"home":true}` | Ends the first setup, with the network just tried or without. `409` = it was already over, or no network has been joined |
| `drive/…` | | [Google Drive](#google-drive) |
| `POST done` | | The phone has finished: the display goes back to the photos |

A body that cannot be read gets `400`, one larger than 4 KB `413`, a path that does not exist `404`.

The requests for photos, folders and details are answered one at a time, because they use the card. `503` = the frame is using it, or too many are waiting: ask again in a while. `404` = there is no card.

While `photo/redraw`, `photo/next` and `photo/show` are at work, `refreshing` is `true` in the status. When the display shows how to connect it stays as it is, and the photo changes behind it: it takes a few seconds instead of 30.

States of `GET wifi`:

| State | Meaning |
|---|---|
| `no` | No network has been tried |
| `trying` | It takes up to 25 seconds |
| `joined` | Done. After the setup, the frame is already on the new network |
| `wrong` | Wrong password |
| `far` | The network cannot be found |
| `failed` | The router does not answer |

While it tries, the frame may not answer for a few seconds: the radio changes channel. If the new network does not work, it goes back to the previous one.

## Photos

`GET photos` lists the files of the chosen folder and of those inside it, in no particular order. They can be thousands:

```json
[{ "path": "2025/sea.jpg", "bytes": 245760, "changed": 1798752554 },
 { "path": "IMG_4410.HEIC", "bytes": 2100000, "changed": 1798752554, "problem": "format" }]
```

`path` starts from the main folder of the card and is the name of the photo in every other request. `changed` is the date of the file, in seconds. `with` is the `path` of the photo that people put together with this one. `problem` is there if the photo cannot be shown: `format`, `large`, `panel` (a `.pfr1` file for another display) or `damaged`, which is only known after trying to show it.

**Adding.** Send one file for each request, at most 4 MB: a JPEG, a PNG or a [`.pfr1`](PFR_FORMAT.md). The page sends JPEG files with the shortest side as long as the longest side of the display, and an EXIF block with only the date and a thumbnail of 160 pixels. The name is changed if the card does not accept it or if another photo already has it. Sending the same photo twice leaves only one.

**Sent from the phone.** When `photos.source` is `internal`, these requests are about the photos sent from the phone. With a card (`card.present` in the [status](#status)) they are all in its folder `Photo Frame`, and `photo/show` puts one on the display. Without a card the frame keeps only those on the display, so there is an order to follow: send one photo, or two and then `photos/together`, and at the end `photo/show` with the first one. The new photos appear only then, and the others are deleted as soon as they are on the display.

## One photo

With `?path=2025/sea.jpg`, percent-encoded, in all these requests.

- **`photos/thumbnail`** is a JPEG of about 160 pixels: the one written in the photo by the phone, or by whoever prepared the `.pfr1`. Otherwise the frame makes it, in about one second.
- **`photos/view`** is for the preview: a JPEG with the shortest side of 480 pixels, or the whole `.pfr1` file, always in version 2.
- **`v=`** with the value of `changed` in both of them: the browser may keep the answer forever, and the address changes together with the file.
- **Errors** of both: `404` = it is no longer there, `415` = it cannot be opened, `503` = the frame is busy, ask again in a while.
- **Headers:** those of [the preview](#photos-for-the-preview), and `X-Photo-Drawn`: `date`, `name` or `date,name` if they are already written on the photo.
- **`photos/own`** is `{"brightness":1.8,"contrast":1.4,"saturation":1.2,"dithering":"stucki","dithering_strength":0.8,"fit":"crop"}`, only with the values that are different from the [settings](SETTINGS.md). `fit` is `pairs`, `crop` or `whole`. `with` is there if the photo was put together with another one, and `"second":true` if the other one goes first: only `photos/together` changes them. To go back to those of all the photos, send `null`. They do nothing on `.pfr1` files.

## Google Drive

How it works, and the key that the firmware needs, are in [GOOGLE_DRIVE.md](GOOGLE_DRIVE.md). The frame asks Google and waits for the answer, which takes about one second: these requests are answered one at a time together with those for the photos, so `503` = ask again in a while.

With `photos.source` = `drive`, the requests about photos are about those already downloaded. They cannot be added or deleted from here: `409`.

| Request | Body | Answer |
|---|---|---|
| `POST drive/start` | | `{"address":"https://accounts.google.com/…"}`: where the browser has to go. It comes back to the page of the frame with `#drive?state=…&code=…`, or `error=access_denied` if people did not give the permission. `409` = the frame is not on the home WiFi |
| `POST drive/finish` | `{"state":"…","code":"…"}` | Ends the sign-in with what was in the address |
| `GET drive/folders?in=root` | | `{"folders":[{"id":"1aB","name":"2026"}],"photos":12,"more":false}`: what is in a folder. `in` is an `id`, `root`, or `shared` for the folders of other people. `more` = Google has other files there, and `photos` is not complete |
| `POST drive/folder` | `{"id":"1aB","name":"2026"}` | From now on the photos come from that folder |
| `POST drive/check` | | Looks at once whether there are new photos in the folder. In the status there is `drive.checking` until it has finished: if `checked` is still the same, Google did not answer. `409` = the source is not Google Drive, or there is no WiFi |
| `POST drive/out` | | Signs out. The frame forgets the authorization, and the photos that it had downloaded, in any case: a problem means that Google does not know it |

When something goes wrong with Google the answer is `502 {"problem":"…"}`:

| Problem | Meaning |
|---|---|
| `sign_in` | The authorization is no longer valid, or Google refused the code |
| `permission` | People signed in without the permission to read |
| `missing` | The folder does not exist. In `drive/finish`: that sign-in did not start here, or the frame restarted in the meantime |
| `refused` | Google does not accept the request: the key may be wrong |
| `unreachable` | No internet, or Google is not answering |

## Details

```json
{
  "board": "ProS3-D with the 7.3\" display", "id": "a0:b1:c2:d3:e4:a7",
  "chip": { "model": "ESP32-S3", "revision": "0.2", "cores": 2, "mhz": 240, "celsius": 38 },
  "ram": { "total": 327680, "free": 151552, "least": 98304 }, "psram": { "total": 8388608, "free": 7340032 },
  "flash": 16777216,
  "software": { "version": "2.0.0", "build": "439cd05 2027-01-01", "system": "v5.5.5", "language": "en", "used": 1514031, "room": 3145728 },
  "card": { "type": "SDHC", "format": "FAT32", "bus": "SDMMC", "khz": 40000, "total": 31914983424, "free": 28800000000 },
  "wifi": { "dbm": -61, "channel": 6, "address": "192.168.1.40" },
  "millivolts": 4070, "running": 7860, "started": "button", "woke": { "by_itself": 12, "by_button": 3 }, "faults": 0
}
```

Sizes are in bytes. `build` is the commit of the sources, with `+` if they had changes not yet committed. `started` is why the board started: `power` (also with RST), `restart` (decided by the software, or by the computer), `timer`, `button`, `crash`, `hang` or `voltage`. `faults` counts the last three, ever. `running` is in seconds. `card` is missing if the frame is using it for something else, `wifi` on the network of the frame.

## Photos for the preview

To show the effect of a setting the page needs a photo that has not been converted yet. `GET photos/example?turned=0&n=0&rough=1` gives one, as a JPEG:

| Parameter | Meaning |
|---|---|
| `n` | The first one is the current photo, or the one after it if that is a `.pfr1` file; then the following ones, in the order in which they will be shown |
| `turned=1` | Only the photos turned the other way from the frame |
| `rough=1` | The thumbnail that phones write inside their photos: it takes less than a second. It may be empty. Without `rough` the frame reads the whole photo and makes a copy with the shortest side of 480 pixels: from 5 seconds for 12 megapixels to 10 seconds for 50 |

The headers `X-Photo-Path` and `X-Photo-Own` (the same as `photos/own`), both percent-encoded, `X-Photo-Name` (percent-encoded), `X-Photo-Taken`, `X-Photo-Shape` (width and height, upright) and `X-Photo-Id` describe the photo. The JPEG says how to turn it, and a thumbnail may have black bands around: the shape tells how much to cut.

`404` = there are no others. `503` = something more urgent has interrupted it: ask again in a while. Whoever presses the button comes first, and then all the other requests.

The whole photo is never sent: over WiFi the board manages about 100 KB a second, and 8 MB would take more than a minute.

## Weather

For the bar with [the day and the weather](DEVICE_UX.md#the-day-and-the-weather). The frame asks [Open-Meteo](https://open-meteo.com/), which needs no key.

| Request | Answer |
|---|---|
| `GET weather/cities?name=Rome&language=en` | `[{"name":"Rome","where":"Lazio, Italy","latitude":41.89,"longitude":12.48,"country":"IT"}]`: up to 8, and `[]` if there are none. The chosen one is written in the [settings](SETTINGS.md). `409` = the frame is not on the home WiFi, `502` = the service did not answer, `503` = ask again in a while |

## Status

```json
{
  "mode": "ready",
  "display": "photo",
  "refreshing": false,
  "address": "photoframe-a7.local",
  "hotspot": "PhotoFrame-A7",
  "version": "2.0.0",
  "next_change": "15:58",
  "panel": { "id": "GDEP073E01", "width": 800, "height": 480, "ppi": 128, "inches": 7.3, "colors": 6 },
  "features": { "card": true, "internal": true, "drive": true, "led": true },
  "battery": { "percent": 93 },
  "cable": true,
  "clock": true,
  "wifi": { "network": "Home", "bars": 3, "lost": false, "own": false },
  "card": { "present": true, "photos": 786 },
  "picture": "fb9ddbed",
  "outdated": false,
  "prepared": false,
  "photo": [{ "path": "2026/Lake.jpg", "name": "Lake", "taken": "2026-05-01" }],
  "drive": { "state": "on", "account": "mario.rossi@example.com", "folder": "Holidays", "id": "1aB", "photos": 214, "ready": 12, "checked": "2027-01-01T13:45" },
  "weather": { "sky": "partly_cloudy", "high": 13, "low": 5 },
  "memory": { "used": 204800, "total": 10354688 },
  "problems": [{ "id": "card_missing", "code": "SD-01" }],
  "settings": {}
}
```

| Name | Meaning |
|---|---|
| `mode` | `setup` = the first setup is not over. `code` = the code is needed, and nothing else is written. `ready` |
| `display` | `welcome`, `photo`, `connect`, `no_photos`, `problem`, `battery`, `confirm_reset`, or empty if it is not known |
| `next_change` | Time of the next photo. Missing if the frame is on battery, if it changes only with the button or if the time is not known |
| `battery` | Missing on boards without one. Without `percent` the sensor does not answer |
| `clock` | `false` = the frame does not know the time |
| `wifi.own` | The frame is used without home WiFi |
| `wifi.lost` | The home WiFi cannot be found, and the phone is on the network of the frame |
| `card.photos` | In the chosen folder. Missing until the frame looks for the next photo |
| `picture` | Changes together with the picture of `GET photo`. Missing if there is none |
| `outdated` | That picture was made with other settings |
| `prepared` | The current photo is a `.pfr1` file: colors and crop cannot change |
| `photo` | The current photo, or the two of a pair. `taken` is missing if it is not known. `drawn` is `["date"]`, `["name"]` or both if they are already part of the picture |
| `drive` | `state` is `off`, `on` or `expired`, when people have to sign in again. `folder` and its `id` are missing until it is chosen. `photos` = how many it has, `ready` = how many are already on the frame, `checked` = when Google was asked: they are missing until the frame has read the list. The whole part is missing if the firmware was compiled without a [key](GOOGLE_DRIVE.md#the-key-of-the-app) |
| `weather` | The forecast of today, as the display would show it, in the chosen unit. `sky` is `clear`, `partly_cloudy`, `cloudy`, `fog`, `rain`, `snow` or `storm`. Missing if no city was chosen, or if the forecast has not arrived |
| `memory` | Internal memory, in bytes |
| `settings` | All of them, as in [SETTINGS.md](SETTINGS.md) |
