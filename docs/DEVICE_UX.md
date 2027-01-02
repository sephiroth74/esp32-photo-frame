# Frame behaviour

Describes what the display shows, what the buttons do and what happens when something goes wrong. The images come from the same code that will run on the board (`photoframe screens`), at actual size for the 7.3" panel.

**Where we are:** screens, gestures, timing and reactions to errors are written in `core/src/app/flow.cpp` and tested in `core/tests/test_flow.cpp`. The firmware in `firmware/src/app/` runs them on the board: photos, sleep, button, LED, battery, WiFi and first setup work. Photos can be copied to the SD card, sent from the phone or taken from Google Drive.

## Rules

1. **A refresh takes about 30 seconds and uses battery.** The display is redrawn only if something useful changes.
2. **Whoever presses always gets an answer.** If the display does not change, the LED answers.
3. **Errors appear where you caused them.** If you get something wrong on the phone, the message is on the phone.
4. **If the photo can stay, it stays.** The Problem screen appears only if there is nothing to show, or if you pressed NEXT and expect an answer.
5. **Every problem says how to fix it.** The short code is only there to ask for help.

## Buttons and LED

| Button | Function |
|---|---|
| **NEXT** | The only programmable one. What counts is how long it is held |
| **RST** | Restarts the board and redraws. It erases nothing |

| Hold NEXT for | LED | When you release |
|---|---|---|
| less than 3 s | white flash | **short** gesture |
| 3 to 10 s | steady blue | **long** gesture |
| 10 to 20 s | blinking red | nothing happens: use it to cancel |
| 20 s | steady red | [Erase everything?](#7-erase-everything) opens, without waiting for the release |

The LED can be turned off in the settings: gestures work all the same.

The LED also answers after the gesture:

| LED | Meaning |
|---|---|
| pulsing blue | Working on it: the display is about to change |
| blue flash | Done: the instructions on the display are still valid |
| three red flashes | Tried again but the problem is still there, or not possible right now |

**Full reset:** erases WiFi, Drive sign-in, settings and the photos in the internal memory, then goes back to Welcome. The SD card is not touched. It only starts after a confirmation: 20 seconds to ask for it, then a second press of 3 seconds.

## Status bar

<img src="images/frame/status-bar.png" width="480">

It is at the top of every screen except Photo, which stays clean and only shows the problem icons.

| Element | Meaning |
|---|---|
| Date and time | When the screen was drawn. It says "Updated" because the display does not update by itself: on Problem it tells how long the problem has been there |
| WiFi | 1 to 3 bars; those that are off are thin lines. With the red warning: home WiFi not found |
| Battery | Level and percentage, in red below 20%. The bolt means that the USB cable is plugged in |
| Cloud or card with a warning | Another current problem, different from the one the screen already explains |

A value that is not known does not appear:

- **Welcome:** only the battery. Time and WiFi are known after setup.
- **Problem, Battery and Erase everything?:** WiFi only appears if it was already on. Turning it on would cost energy or make you wait.
- **Photo, right after a restart:** with the cable, the frame waits for the home WiFi before drawing the bar, up to 15 seconds. If it takes longer, WiFi and time appear at the next change.
- **Time:** the board keeps it while it sleeps, and corrects it once a day from the internet while the display refreshes. Without home WiFi, it is corrected by the phone.
- **Battery without a sensor, or a sensor that does not respond:** no icon.

## Language and font

They are chosen at compile time, so the firmware only contains what it needs. The language can be English or Italian. Three fonts are ready and others can be added: see [core/fonts](../core/fonts/README.md).

From left to right: `ubuntu` (default), `atkinson`, `lora`.

<img src="images/frame/fonts.png" width="600">

## Moving from one screen to another

```mermaid
flowchart TD
    Start([First start or full reset]) --> W[1 Welcome]
    W -->|home WiFi set| C[3 Connect]
    W -->|used without home WiFi| P[2 Photo]
    P -->|timer or short NEXT| P
    P -->|NEXT 3 s| C
    C -->|NEXT, Done or 10 min idle| P
    P -->|there are no photos| N[4 No photos]
    N -->|a photo arrives| P
    P -->|nothing to show| E[5 Problem]
    E -->|fixed| P
    E -->|NEXT 3 s| C
    P -->|empty battery| B[6 Battery]
    B -->|charged or cable plugged in| P
    P -->|NEXT 20 s| R[7 Erase everything?]
    R -->|short NEXT or 2 min idle| P
    R -->|NEXT 3 s: erase| W
```

Empty battery and NEXT for 20 seconds apply to every screen.

---

## 1 Welcome

<img src="images/frame/1-welcome.png" width="240"> <img src="images/frame/1-welcome-landscape.png" width="400">

**When it appears:** at the first start and after a full reset.

**What it is for:** the QR code connects the phone to the network created by the frame, then the setup page opens by itself. Android often shows "Sign in to network" under the name of the network instead: one tap opens the page. Network and password are written out for those who cannot scan the code. The password is random and stays the same until the reset.

| Gesture | Effect |
|---|---|
| Short or long | Turns the network back on for another 10 minutes. The display does not change, blue flash |
| By itself | On battery it turns the network off after 10 minutes and sleeps. The screen stays and NEXT turns it back on |

| If this happens | What you see | The frame |
|---|---|---|
| The network does not show up on the phone | "Can't see the network? Press NEXT" | It had gone to sleep: turns the network back on |
| The phone is connected but the page does not open | "Tap “Sign in to network” on the phone, or go to 192.0.2.1" | Answers at that address too. On Android the browser only reaches it after the phone has accepted the network |
| The phone warns that the network has no internet | The phone's message: choose to stay connected | Nothing: this is normal |
| Wrong home WiFi password | Error **on the phone**, which can try again | Stays on Welcome, saves nothing |
| Home WiFi too far away, or 5 GHz only | Error **on the phone** with the reason: the board only uses 2.4 GHz | As above |
| The phone disconnects halfway | Welcome stays on the display | Only saves at the end: start again |
| Setup ends while the display is still drawing | Welcome finishes first, then Connect appears | Remembers the request and runs it afterwards |

## 2 Photo

<img src="images/frame/2-photo.png" width="190"> <img src="images/frame/2-photo-icons.png" width="190"> <img src="images/frame/2-photo-icon-drive.png" width="190"> <img src="images/frame/2-photo-icon-sd.png" width="190">

**When it appears:** it is the normal state. No text on the photo.

**Icons in the corner:** they appear only if there is something to do, and disappear with the first photo drawn after the fix.

| Icon | Meaning | When it appears |
|---|---|---|
| Battery | 20% or less, and the cable is not plugged in | At the next photo change |
| WiFi with a warning | Home WiFi unreachable | After 3 attempts in a row |
| Card with a warning | SD removed or unreadable, or no photo can be opened | After 3 attempts in a row |
| Cloud with a warning | Google Drive is not responding, or needs a new sign-in | After 3 attempts; at once if a new sign-in is needed |

| Gesture | Effect |
|---|---|
| Short | Next photo |
| Long | Opens Connect |
| RST | Redraws the same photo |
| By itself | Changes photo every 4 hours, never from 23:00 to 7:00. Both values can be set. With [the day and the weather](#the-day-and-the-weather) it also redraws the same photo once a day |

| If this happens | What you see | The frame |
|---|---|---|
| A photo is damaged or in an unreadable format | The photo after it | Skips it and reports it on the Photos page. Does not try it again until the file changes |
| A photo is too large for the board (see [below](#photos-the-board-can-convert)) | The photo after it | As above |
| A `.pfr1` photo is for another panel | The photo after it | As above |
| All the photos were deleted | No photos | |
| The SD card was removed or cannot be read | The photo stays. After 3 attempts the icon appears | Tries again at the next change |
| The SD card stops responding for a moment, or has a weak spot | Nothing | Restarts the card and tries the same photo once more, then the one after it. If it fails three times, `SD-02` |
| No photo can be opened | As above | Tries at most 10 photos per wake-up, to save the battery |
| One of these two cases, but you pressed NEXT | Problem `SD-01`, `SD-02` or `IMG-01`: whoever presses wants to know why | Tries again every hour |
| WiFi or Drive do not respond | The photo stays. After 3 attempts the icon appears | Goes on with the [photos already downloaded](#photos-on-google-drive), and tries again at the next change |
| WiFi or Drive do not respond, no other photo was downloaded, and you pressed NEXT | Three red flashes | Could not load a new one |
| The Drive sign-in expired or was revoked | The photo stays, with the cloud | Does not wait for 3 attempts: it does not solve itself |
| The download is interrupted | Nothing | Discards the incomplete file and tries again at the next change |
| You press NEXT during the refresh, or while the next photo is being prepared | Pulsing blue. The change starts as soon as both have ended | Remembers a single press, the last one |
| The time is not available | Nothing | Changes photo at regular intervals, without the night pause, until it gets the time back |

The frame keeps a copy of the current photo in its internal memory, without icons. It can therefore redraw it after Connect or after RST even if SD and network are gone.

**Photo turned the other way from the frame**, for example a landscape photo on a portrait frame. From left to right: cropped, whole, in a pair.

<img src="images/frame/2-photo-other-way.png" width="600">

With a 4:3 photo on the 7.3" panel, cropping removes about 55% of the image, the pair about 9%. Square photos are always cropped. The choice applies to the photos that the board converts: `.pfr1` files are shown as they are, and never make pairs.

**How pairs are made:** when it is the turn of a photo turned the other way, the next one like it, in the same order, comes with it: the first above and the other below, or on the left and on the right if the frame is landscape. When the turn of the other one comes, it is skipped, because it has already been shown. The photo stays alone, and whole, if there is no other among the 32 that follow, or if the three tried cannot be opened. These pairs only have photos turned the other way. When [people choose the two photos](WEB_UX.md#photos), one of them may be turned like the frame: it is enlarged if needed, and cropped around its center to fill its half.

**Pairs chosen by people:** on the [Photos page](WEB_UX.md#photos) two photos can be put together. They are then always shown together, when it is the turn of the first one chosen, whatever the setting says. The automatic pairs leave them alone. If one of them is deleted, or the frame is turned, each goes back to being a photo like the others.

**Settings that change this screen**, all from the phone or the apps. [Names and limits](SETTINGS.md):

| Setting | Default | Alternatives |
|---|---|---|
| Photos turned the other way | in pairs; an unpaired one whole, with white borders | always cropped, always whole |
| Source | SD card, if the frame has a slot | photos sent from the phone, Google Drive; only those the frame supports |
| Folder | all the photos | only one folder |
| Order | random, without repeating until all have been shown | by file name |
| Photo change | every 4 hours | from 5 minutes to 30 days, or only with NEXT |
| Night pause | 23:00 to 7:00 | other times, or no pause |
| Problem icons | on | off |
| Bar on the photo | none | status bar: date and time, WiFi, battery; normal or small. Or [the day and the weather](#the-day-and-the-weather). Both at the top or at the bottom |
| City, and unit of the temperatures | none, °C | any city; °F |
| Text on the photo | none | date taken, photo name, or both |
| Position of the text | bottom left | bottom or top; left, center or right |

With status bar and text turned on, with a small bar at the bottom, and with text on a pair:

<img src="images/frame/2-photo-bar-and-text.png" width="190"> <img src="images/frame/2-photo-small-bar.png" width="190"> <img src="images/frame/2-photo-pair-and-text.png" width="190">

**Date taken:** the one the camera wrote in the photo. If it is missing, the one in the name of the file, like `IMG-20250814-WA0001` or `2025-08-14 18.30`: WhatsApp removes the first one, and `.pfr1` files do not have it. Without either, no date is written.

**Name:** the one of the file, without folder and extension. Emoji are left out. A name in an alphabet that the fonts do not have, like Greek or Chinese, is not written.

In a pair each photo has its own text, in the same position of its half. The text never covers the bar or the icons. Texts that are too long end with "…".

The status bar takes a white strip at the top or at the bottom, and covers that part of the photo. It is 8 mm high, or 5 mm when it is small. The time is that of the last drawing, not the current one: this is why it says "Updated".

### The day and the weather

<img src="images/frame/2-photo-day-bar.png" width="240">

Another bar, in place of the status bar: the day on the left, and on the right the weather of the whole day with the highest and the lowest temperature. They do not become old during the day, unlike the time or the current temperature.

- **Room:** the bar is 16 mm high, too much to hide a part of the photo. So photos only get the rest of the screen: single ones, whole ones with their white borders, and pairs. Turning the bar on or off, or moving it, converts the photo again. `.pfr1` files are the exception: they were made for the whole screen and cannot be resized, so there the bar covers 16 mm.
- **New day:** at the end of the night pause, or just after midnight without the pause, the frame redraws the same photo with the new day, even when photos only change with NEXT. The next photo comes when it would have come anyway. If it comes within the hour, the frame waits for that one instead of drawing twice.
- **City:** people look for it by name on the phone. Without a city the bar only shows the day.
- **Forecast:** from [Open-Meteo](https://open-meteo.com/), which receives the position of the city rounded to about one kilometre. With the cable the frame asks every 3 hours. On battery once a day, while the WiFi is on to correct the clock. Every answer has seven days, so the weather stays even if the internet is missing for a few days. After that, only the day is drawn.
- **Symbol:** rain and snow count from one millimetre in the day. Without them, what counts is how long the sun shines: most of the day, part of it, or little.
- **Problems:** there is no status bar to tell them, so they appear as icons in the corner of the photo, like without a bar.
- **If the time is not known,** there is no day to write, and its strip stays white. After a restart the frame waits for the WiFi up to 15 seconds, on battery too.

## 3 Connect

<img src="images/frame/3-connect.png" width="240"> <img src="images/frame/3-connect-without-home-wifi.png" width="240"> <img src="images/frame/3-connect-with-cable.png" width="240"> <img src="images/frame/3-connect-landscape.png" width="400">

**When it appears:** with NEXT for 3 seconds, and after setting the WiFi.

**What it is for:** opens the settings on the phone. The QR code contains the numeric address and the code, so it also works where the address written below is not recognised. That address ends with the same two characters as the network (`photoframe-a7.local`), so two frames in the same home do not get mixed up. The code changes every time; a phone that is already connected does not have to enter it again.

**Second version:** if the home WiFi cannot be found, the frame creates its own network and says so. This allows fixing the WiFi without a reset. The same version, without that sentence, is for those who use the frame without home WiFi.

| Gesture | Effect |
|---|---|
| Short or long | Closes and goes back to the photo |
| "Send to the frame" or "Done" on the phone | As above |
| By itself | Closes after 10 minutes without activity on the phone. On battery the network goes off, with the cable the frame stays reachable: this is why there the screen says "Always active while the cable is plugged in" instead of the time |

| If this happens | What you see | The frame |
|---|---|---|
| The phone is on another network, or uses mobile data | The page does not open. The display says which WiFi to be on | |
| The WiFi name has emoji, other alphabets or is too long | "on your home Wi-Fi" instead of the name | |
| Wrong code | Error **on the phone** | After 5 errors it blocks attempts for one minute |
| The WiFi goes down and comes back | Nothing, the phone reconnects | Tries again. If the address is the same it does not redraw |
| The WiFi goes down and does not come back | The second version | Creates its own network |
| You stop using the home WiFi, from the phone | The second version | Creates its own network |
| The router assigns another address | Connect redrawn with the new code | The previous QR code is no longer valid |
| The upload is interrupted | Error **on the phone**, which can try again | Discards the incomplete file |
| Memory full | Error **on the phone**, before the upload starts | |
| You press NEXT during an upload | Three red flashes | The upload goes on. This includes the 20 seconds of the reset |
| The time is not available | "Active for 10 minutes" instead of the time | |

## 4 No photos

<img src="images/frame/4-no-photos.png" width="240">

**When it appears:** the source works but is empty. Usually after setup, or if you delete all the photos.

**What it is for:** like Connect, with instructions to add photos. The line about the SD card only appears on boards with a card slot. With Google Drive as the source, it says to add photos to the folder there. Code and QR stay valid as long as the screen is on the display.

| Gesture | Effect |
|---|---|
| Short or long | Looks for photos again. If there are none it opens the connection again: blue flash |
| By itself | On battery it sleeps after 10 minutes. It checks again at the time of the photo change, without redrawing |

| If this happens | What you see | The frame |
|---|---|---|
| The first photo arrives | The photo, as soon as the upload ends | Stays reachable, so you can keep uploading |
| You scan the QR code while the frame sleeps | "Page not opening? Press NEXT" | Turns back on with the same code |
| The router changed the address | The screen redrawn with the new code | |
| The home WiFi is missing | The version with the frame's network | |
| There are files, but none is readable (for example only HEIC) | Problem `IMG-01`, not this screen | |

## 5 Problem

<img src="images/frame/5-problem-sd-01.png" width="190"> <img src="images/frame/5-problem-sd-02.png" width="190"> <img src="images/frame/5-problem-img-01.png" width="190"> <img src="images/frame/5-problem-net-01.png" width="190">

<img src="images/frame/5-problem-drv-01.png" width="190"> <img src="images/frame/5-problem-drv-02.png" width="190"> <img src="images/frame/5-problem-sys-01.png" width="190">

**When it appears:** you pressed NEXT and the source gives no photos, or there is no photo to keep on the display. In the first case the photo comes back after an hour: whoever pressed has already read the message.

| Code | Title | Cause | Remedy written on the display |
|---|---|---|---|
| `SD-01` | SD card not found | The source is the SD card and it is not inserted | Insert it and press NEXT |
| `SD-02` | The SD card can't be read | Unsupported format or faulty card | Check it on a computer: it needs the FAT32 format |
| `IMG-01` | I can't open the photos | There are files, none is readable | They must be JPEG or PNG. Convert them with the app. On boards that [do not convert photos](#photos-the-board-can-convert): this frame needs photos prepared with the app |
| `NET-01` | Home Wi-Fi can't be reached | Drive is needed, no photo already downloaded, no WiFi | Check the router, then press NEXT |
| `DRV-01` | Google Drive needs a new sign-in | Sign-in expired or revoked, no photo already downloaded | Hold NEXT and sign in again from your phone |
| `DRV-02` | Google Drive isn't responding | WiFi works but Drive does not, no photo already downloaded | I'll retry in an hour |
| `SYS-01` | Something went wrong | Three abnormal restarts in a row | Press RST; if it happens again, note the code |

| Gesture | Effect |
|---|---|
| Short | Tries again at once |
| Long | Opens Connect |
| By itself | Tries again every hour. If there was a photo, it comes back after the first hour, with the icon in the corner |

| If this happens | What you see | The frame |
|---|---|---|
| You try again and the problem is fixed | The photo | |
| You try again and the problem is the same | Three red flashes, the display does not change | Avoids a useless refresh |
| You try again and the problem is a different one | The new screen | |
| It tries again by itself and the problem is still there | The previous photo with the icon | Uses the copy in the internal memory |
| As above, but there was no photo | Nothing | Sleeps for another hour |

## 6 Battery

<img src="images/frame/6-battery.png" width="240">

**When it appears:** below 5%, or when the voltage is too low for the board (under 3.45 V: an old battery can get there with more than 5% left). It is drawn while there is still energy for one last refresh, and the photos stop changing. They start again from 10%, or as soon as the cable is plugged in.

| Gesture | Effect |
|---|---|
| Short or long | Checks the charge again. If it is still empty, three red flashes |
| By itself | Checks again every 6 hours |

| If this happens | What you see | The frame |
|---|---|---|
| You plug in the cable and press NEXT | The previous photo | Stays awake and reachable |
| You plug in the cable and do not press | Battery, for 6 hours at most | On the ProS3-D the cable alone cannot wake it up |
| It runs out while Connect is open | Battery instead of Connect | Turns the network off and sleeps |
| You hold NEXT for 20 s | Three red flashes | The full reset needs the cable: there is not enough energy to complete it |
| It runs out completely | Battery stays on the display even without power | |
| The charge sensor does not respond | The bar without the battery | Treats the battery as charged. Reports it on the Information page |

## 7 Erase everything?

<img src="images/frame/7-confirm-reset.png" width="240"> <img src="images/frame/7-confirm-reset-landscape.png" width="400">

**When it appears:** with NEXT for 20 seconds, from any screen.

**What it is for:** asks for confirmation before the full reset and lists what will be lost. Cancelling is the easiest choice, and also what happens if nobody answers.

| Gesture | Effect |
|---|---|
| Short | Cancels and goes back to the photo (to Welcome, if the frame is not set up) |
| Long | Erases everything and starts again from Welcome |
| By itself | Cancels after 2 minutes |
| RST | Cancels |

| If this happens | What you see | The frame |
|---|---|---|
| You press NEXT while the question is still being drawn | Nothing: the question stays | Ignores presses that started before the question was complete |
| The button stays pressed by mistake | The question, then the photo again | Erases nothing: a second press is needed |
| You hold it for more than 10 s | The question stays | The press is cancelled, as on the other screens |
| Photos or commands arrive from the phone | The question stays | Runs them after the answer |
| The power goes out while erasing | Welcome at the restart | Resumes and completes the erasing |

---

## Photos the board can convert

Photos sent from the web page have no limits here: the phone makes them smaller first. Files prepared by the apps (`.pfr1`) are ready to be shown. For those on Google Drive the frame asks Google for a smaller copy. JPEG and PNG files copied onto the SD card are converted by the board, which has little memory. For every board and panel, the section `photos` of the [hardware file](SETTINGS.md#hardware) sets the limits:

| Setting | Meaning | ProS3-D with the 7.3" panel |
|---|---|---|
| `most_megabytes` | Larger files are skipped | 20 MB |
| `most_megapixels` | Photos with more pixels are skipped | 52 megapixels |

Without that section the board converts nothing, and only shows `.pfr1` files.

A photo within the limits is skipped too, if the free memory is not enough when its turn comes.

The transparent parts of a PNG become white. Interlaced PNG files, which are rare, are skipped. A PNG takes more than twice as long as a JPEG with the same number of pixels.

## Photos sent from the phone

With "Your phone" as the source [nothing changes by itself](WEB_UX.md#from-the-phone): a photo stays on the display until people send or choose another one.

- **With the SD card**, the photos sent from the phone all stay in its folder `Photo Frame`. NEXT goes to another one of them.
- **Without the card**, they go straight to the display: one, or two that share the screen. The internal memory only keeps the ones shown, and NEXT draws them again. If you insert a card later, those sent from then on stay there. If you take it away, the display keeps what it shows.

## Photos on the SD card

- **Where:** anywhere on the card, also inside folders, up to eight levels deep. Hidden files and folders are ignored.
- **Which:** JPEG, PNG and `.pfr1` files. If there are only other pictures, for example HEIC, NEXT shows `IMG-01`.
- **Converted only once:** the frame keeps a copy of every converted photo in the hidden folder `.photoframe` of the card. From then on the photo is ready in less than a second, plus the refresh. A copy takes 192 KB for the 7.3" panel and 960 KB for the 7.09" one.
- **The next photo is prepared in advance:** it is converted while the display refreshes, so the next change does not have to wait. If you change the settings or the photos in the meantime, the right photo is converted when its turn comes. On battery the frame sleeps only when it has finished: with a very large photo it takes up to 20 seconds longer, with two of them in a pair up to about 45. With the battery at 20% or less nothing is prepared.
- **Always up to date:** if you replace a photo, or change how photos are converted, the copy is made again. Copies of deleted photos are deleted a few at a time.
- **Card full or write-protected:** the photos are shown all the same, but converted every time, and none is prepared in advance.
- **Your photos are never changed or deleted.** The folder `.photoframe` can be deleted at any time.
- **Order:** adding or deleting photos does not start the round again. New photos may appear in this round or in the next one.

## Photos on Google Drive

- **Which:** all those in the [chosen folder](WEB_UX.md#google-drive) and in the ones inside it, in any format of which Google can make a JPEG.
- **Downloaded before their turn:** up to 10 at a time, while the display refreshes. Without internet the photos keep changing among those already downloaded.
- **Where:** in the hidden folder `.photoframe/drive` of the SD card, or in the internal memory if there is no card. Your own photos on the card are not touched, and 100 MB always stay free.
- **New photos:** on the USB cable the frame looks for them every hour, on battery once a day. They appear when their turn comes.
- **Battery:** the WiFi is turned on only when fewer than 3 of the next photos are left, or for the daily check.
- **Signing out** erases them. The one on the display stays until another takes its place.

[How it works](GOOGLE_DRIVE.md#the-photos).

## Faults without a screen of their own

| If this happens | What you see | The frame |
|---|---|---|
| The display does not respond | Three red flashes | Sleeps for an hour and tries again. On USB power it stays reachable from the phone |
| It hangs or loses power while working | Nothing, it restarts and redraws | If it does not answer for 10 minutes it restarts by itself. At the third restart in a row it shows `SYS-01`. If it cannot even draw that, one attempt per hour |
| A photo makes it crash | The same photo, then the one after the faulty one | Skips the photo it was opening when it crashed |
| The button gets stuck | The photos keep changing | Ignores the button until it is released, otherwise it would keep waking up |
| Damaged settings | Welcome | Starts again as new. The photos stay |
| Power removed during a refresh | Half an image, until the restart | Redraws from the beginning |

## With the USB cable plugged in

- It stays awake and reachable, without having to open Connect.
- If the home WiFi is missing, it tries again every 5 minutes.
- The code only appears on Connect: a new phone needs NEXT for 3 seconds.
- When the cable is unplugged it goes back to sleep, if nobody is using it.

## Decisions made

- **All the screens have been reviewed and approved.** Status bar and texts on the photo are settings too.
- **Font:** chosen at compile time, like the language.
- **Photo:** approved. Pairs, order and times are settings, with the defaults written in its section.
- **Welcome:** approved as it is. A single language, chosen at compile time; network `PhotoFrame-` followed by two characters that differ for every frame.
- **SD removed while there is a photo on the display:** the photo stays, with the icon after 3 attempts. The problem appears only if you press NEXT.
- **Full reset:** asks for confirmation on the display, with the option to cancel.
- **Problem opened by pressing NEXT:** after an hour the photo comes back, with the icon in the corner.
- **Status bar:** on every screen except Photo.
