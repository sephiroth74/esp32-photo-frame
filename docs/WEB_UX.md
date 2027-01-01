# Web pages

These are the pages that the frame serves to phones and computers. **Where we are:** the frame serves first setup, code, Wi-Fi and Information, and keeps the choices made there. Photos, Frame and Google Drive only exist in the draft, which talks to a pretend frame (`web/src/fake.js`). The real one is behind `web/src/api.js`, with the requests described in [API.md](API.md).

To try the draft, with a list of all the situations:

```bash
python3 web/build.py        # needs emscripten
open build/web/draft.html   # on other systems, open the file with a browser
```

The texts are in `i18n/en.json` and `i18n/it.json`, section `web`.

## Rules

1. **You see the frame, not a description of it.** The photo in the small frame is converted by the same engine that runs on the board, with the colors of the real inks. Every choice that changes the photo shows its effect there.
2. **There is no Save button.** Each change is saved at once, and the page says when it will be seen on the display.
3. **The frame only redraws when asked.** A refresh takes 30 seconds and uses battery: changes wait for the next photo, or for "Update now".
4. **Errors appear where you caused them**, and say how to fix them. Problems use the same words as the display.
5. **Phone first.** On a computer the frame stays on the left and the pages change on the right.
6. **Nothing comes from the internet.** The phone may be on the network of the frame, without internet. The page served by the frame is 57 KB compressed; the engine that shows the photos will add about 20 KB.

The language is that of the phone and can be changed. The one on the display stays as compiled.

<img src="images/web/computer.png" width="700">

## First setup

<img src="images/web/setup-1.png" width="180"> <img src="images/web/setup-password.png" width="180"> <img src="images/web/setup-2.png" width="180"> <img src="images/web/setup-3.png" width="180"> <img src="images/web/setup-ready.png" width="180">

It opens from [Welcome](DEVICE_UX.md#1-welcome), with the phone on the network of the frame. Three questions, and the last two already have an answer. The frame keeps nothing until "Finish". The phone also gives the time and the time zone.

| If this happens | What you see |
|---|---|
| Wrong password | The error under the password, which stays written |
| The network is too far away | The error, with the advice to move the frame |
| The network is missing | "The frame only uses 2.4 GHz networks", Search again, or Other network to type a hidden one |
| There is no home Wi-Fi | "Use without home Wi-Fi". Google Drive cannot be chosen |
| There is no SD card | It cannot be chosen, and the page says why. Insert it and press Try again |

## Enter the code

<img src="images/web/code.png" width="180"> <img src="images/web/asleep.png" width="180">

It only appears to those who type the address: the QR code already contains the code. It opens by itself at the sixth digit.

| If this happens | What you see |
|---|---|
| Wrong code | How many attempts are left |
| Five wrong codes | How long to wait, one minute |
| The frame is asleep or the phone is on another network | "The frame isn't answering" and how to wake it up |

## Photos

<img src="images/web/photos.png" width="180"> <img src="images/web/photos-sending.png" width="180"> <img src="images/web/photos-no-card.png" width="180"> <img src="images/web/photo.png" width="180">

- **On battery** the display is showing the code: the page shows the photo that comes back with Done. Change photo picks another one without waiting, because the display is only drawn at the end.
- **On the USB cable** the display is showing the photo: Change photo redraws it, and there is no Done.
- **Adding:** choose the photos and they leave. The phone makes them smaller first, and also converts formats that the board cannot read, if the phone can open them.
- **One photo:** how it will look, Show on the frame, Delete, and its own brightness, contrast, saturation and way of filling the screen.
- **Select:** to delete several photos together.

| If this happens | What you see |
|---|---|
| There are no photos | How to add them |
| The upload is interrupted | How many are missing, and Try again. Those that arrived stay |
| The phone cannot open a file | Its name. The other photos go on |
| They don't all fit | Before starting: how many fit, and "Add the first" ones |
| The memory is full | Add photos is off, and the page says to delete some |
| The SD card is missing | The same words as the display, Try again, or another source |
| Some photos can't be shown | How many, and a list with the reason and the remedy for each one |
| Low battery | To plug in the cable |

## Frame

<img src="images/web/frame.png" width="180"> <img src="images/web/frame-other.png" width="180"> <img src="images/web/frame-texts.png" width="180">

All the [settings](SETTINGS.md), in seven rows. Each row shows its current value without being opened. The small frame stays at the top while you scroll. Opening "Photos turned the other way" shows one of those photos as an example.

For brightness, contrast and saturation, 0 is the value recommended for the panel.

## Wi-Fi

<img src="images/web/wifi.png" width="180"> <img src="images/web/wifi-lost.png" width="180">

| If this happens | What you see |
|---|---|
| The new network does not work | The error. The frame stays on the previous one |
| The new network works | This page closes: to which network to connect the phone, and the address. The display shows the new QR code |
| You stop using the home Wi-Fi | The display shows the network of the frame, with its password |
| The home Wi-Fi is not found | The phone is on the network of the frame: check the router or choose another network |

## Google Drive

<img src="images/web/drive-code.png" width="180"> <img src="images/web/drive-expired.png" width="180">

The password is entered on Google's page, never here. The frame only sees the photos added from here or from the app, in a folder that it creates: this is the only permission Google gives to devices that sign in with a code. To be confirmed by the test at the start of phase 4.

| If this happens | What you see |
|---|---|
| The sign-in expires | The photos already downloaded keep changing. Sign in again |
| The code expires before you confirm | Get a new code |
| The frame has no home Wi-Fi | To choose one |

## Information

<img src="images/web/info.png" width="180">

Problems first, with code and time, then battery, memory, display and version. "Copy the details" prepares a text for those who help. The full reset is only explained: it is done [with the button](DEVICE_UX.md#7-erase-everything), in front of the frame.

## To be built

These do not exist in `core/` or in the firmware yet:

- adjustments of a single photo, which have to stay with the photo;
- previews for the list: the small picture that phones and cameras put inside the JPEG, or the name when there is none;
- the requests for the photos, and the list loaded a piece at a time: the card can hold thousands of them.

The frame cannot use https, so the code protects it from the others at home, not from someone who can record the traffic of the same network.
