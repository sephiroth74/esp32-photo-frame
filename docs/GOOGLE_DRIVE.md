# Google Drive

How the frame reaches the photos in someone's Google Drive. What people see is in [WEB_UX.md](WEB_UX.md#google-drive), what the page asks the frame in [API.md](API.md#google-drive), what people are promised in the [privacy policy](https://sephiroth74.github.io/esp32-photo-frame/privacy/).

**Where we are:** signing in, choosing the folder, showing its photos and signing out work on the frame.

## Signing in

Everyone signs in to their own Drive, and the frame can only read. It never sees the password.

```mermaid
sequenceDiagram
  participant P as Phone
  participant F as Frame
  participant G as Google
  participant S as Public website
  P->>F: Sign in
  F-->>P: address of Google, with the state
  P->>G: account and permission
  G-->>P: go to the website, with the state and a code
  P->>S: /back/
  S-->>P: go to the frame, at the address in the state
  P->>F: state and code
  F->>G: code and verifier
  G-->>F: authorization
```

- **The website in the middle** is needed because Google only sends people back to public addresses with https, and a frame at home has none. Its page (`site/src/back.js`) only accepts addresses that can be at home.
- **The state** is 22 random characters, a dot and the address of the frame. The frame accepts one state, once.
- **The verifier** never leaves the frame except towards Google, encrypted ([PKCE](https://www.rfc-editor.org/rfc/rfc7636)). Whoever reads the code on its way, in the website or in the WiFi at home, can do nothing with it.
- **The permission** is `drive.readonly`. It covers the whole Drive, because Google has none for reading a single folder.

If the board restarts halfway, the state is lost and people have to start again.

## What the frame keeps

In its internal memory (`firmware/src/storage/vault.cpp`), never in the settings file: the authorization, the address of the account, the folder. The authorization gives a key that lasts one hour and stays in RAM. It is never sent to the page, and never written on the serial port.

- **Sign out** asks Google to cancel the authorization, then erases it together with the photos downloaded from Drive and their list. The one on the display stays until another takes its place. If Google does not answer it is erased anyway, and the page tells people to remove the app from their Google Account.
- **The full reset** erases it without telling Google. It does not touch the SD card: the photos downloaded there are erased when the card is used again by a frame without a sign-in.
- **If Google refuses it**, the frame erases it and keeps account and folder: signing in again with the same account finds the folder as it was.

- **Another account**, or a folder that is no longer chosen: the photos downloaded from it are erased.

## The photos

`core/src/app/drive_photos.cpp` decides what to ask and what to keep, with tests against a pretend Google (`test_drive_photos.cpp`). `firmware/src/app/supply.cpp` runs it on the board.

- **The list** has all the photos in the chosen folder and in those inside it, up to eight levels deep: 5000 photos and 300 folders at most. Names, dates and sizes, not the photos. It is a file, so the frame knows which photo comes next without asking Google. Photos deleted or changed in Drive are deleted from the frame when the list is read again.
- **The photos are downloaded before their turn**, up to 10 at a time. They go into a hidden folder that `Library` reads like any other. Order, pairs, converted copies and settings therefore work as with the photos on the card, and without internet the photos keep changing among those.
- **Google makes them smaller:** the frame asks for a JPEG whose shortest side is as long as the longest side of the panel, already upright. It takes from 100 to 300 KB even for a photo of 20 MB, and it also works for formats that the board cannot open. The date known to Google is written into the file, because these copies may lose it.
- **The originals** are downloaded only if they are `.pfr1` files, which must not change, PNG files up to 500 KB, or if Google has no smaller copy. In the last case they must be JPEG or PNG, within the limits of the board and 4 MB. Small PNG files are drawings: in the JPEG made by Google their transparent parts become black, while the board makes them white.

The address of the smaller copy is the `thumbnailLink` of the file, with another size at the end. Google documents the address but not the sizes. It opens without authorization, so the frame does not send it there. If one day it stops working, the originals remain.

| | With an SD card | Without |
|---|---|---|
| Where they are | `.photoframe/drive` on the card | In the internal memory |
| How many | All those already shown too, as long as 100 MB are left free | As many as fit, the next ones first |
| Converted in advance | Yes, like the other photos of the card | No: when their turn comes |

**When the frame connects:**

| | On the USB cable | On battery |
|---|---|---|
| List | Every hour | Once a day, during a photo change |
| Photos | When one of the next 10 is missing | When fewer than 3 are left, during a photo change |

If a photo is needed at once, for example right after choosing the folder, the frame connects in any case and downloads two. The others arrive while the display refreshes.

## The key of the app

Google wants to know which app is asking. The key is the same in every frame made from the same firmware, and it opens nobody's Drive. It is not in this repository: **without a key the firmware compiles, and the frame has no Drive page**.

To make one, in the [Google Cloud console](https://console.cloud.google.com):

1. Create a project and turn on the **Google Drive API**.
2. Under **Google Auth Platform**, give the app a name and add the permission `drive.readonly`.
3. Under **Clients**, create one of type **Web application**. Among the redirect addresses write the one of the website, with the slash at the end: `https://sephiroth74.github.io/esp32-photo-frame/back/`. With a website of your own, made by `site/build.py`, write that one instead: the firmware uses the first https address in the key.
4. Download the key and put it in `~/.config/photoframe/`, with its name `client_secret_….json`. `firmware/scripts/core.py` takes it from there.
5. Under **Audience**, publish the app. It needs a home page and a privacy policy. As long as it is in testing, people have to sign in again every 7 days.

Google says that the app must be verified. **For fewer than 100 people [it is not needed](https://support.google.com/cloud/answer/13464323)**: they see a warning the first time, and go on from Advanced. Adding a logo starts the verification.

Whoever has the firmware file can find the key in it. Alone it opens nobody's Drive, but another app could use it to present itself as yours, and whoever signs in there counts among your 100 people. So do not share firmware files, or the key, with people you do not know.
