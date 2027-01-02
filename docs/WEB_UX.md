# Web pages

These are the pages that the frame serves to phones and computers. **Where we are:** the frame serves all of them. The draft talks to a pretend frame (`web/src/fake.js`). The real one is behind `web/src/api.js`, with the requests described in [API.md](API.md).

To try the draft, with a list of all the situations:

```bash
python3 web/build.py        # needs emscripten
open build/web/draft.html   # on other systems, open the file with a browser
```

The texts are in `i18n/en.json` and `i18n/it.json`, section `web`.

## Rules

1. **You see the frame, not a description of it.** The photo in the small frame is converted by the same engine that runs on the board, with the colors of the real inks. Every choice that changes the photo shows its effect there.
2. **There is no Save button.** Each change is saved at once, and the page says when it will be seen on the display.
3. **The frame only redraws when asked.** A refresh takes 30 seconds and uses battery: changes wait for the next photo, or for "Update now". That button stays at the bottom as long as the display does not show the last changes. If the display is already updating, it becomes "Update again" and the frame starts over as soon as it has finished.
4. **Errors appear where you caused them**, and say how to fix them. Problems use the same words as the display.
5. **Phone first.** On a computer the frame stays on the left and the pages change on the right.
6. **Nothing comes from the internet.** The phone may be on the network of the frame, without internet. The page served by the frame is 90 KB compressed, with the engine that shows the photos.
7. **Material 3, with the colors of the inks.** The style is ours (`web/src/style.css`): the library of Google would add 60 KB and is no longer developed. Buttons, switches, sliders, rows and navigation follow its rules, and the text keeps the font of the display.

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
| There is no SD card | It cannot be chosen, and the page says why. Insert it and press Try again. Meanwhile "Your phone" is already chosen |

## Enter the code

<img src="images/web/code.png" width="180"> <img src="images/web/asleep.png" width="180">

It only appears to those who type the address: the QR code already contains the code. It opens by itself at the sixth digit.

| If this happens | What you see |
|---|---|
| Wrong code | How many attempts are left |
| Five wrong codes | How long to wait, one minute |
| The frame is asleep or the phone is on another network | "The frame isn't answering" and how to wake it up. The page keeps looking for it, and opens again by itself |

## Photos

<img src="images/web/photos.png" width="180"> <img src="images/web/photos-sending.png" width="180"> <img src="images/web/photos-select.png" width="180"> <img src="images/web/photos-no-card.png" width="180"> <img src="images/web/photo.png" width="180"> <img src="images/web/photo-pair.png" width="180"> <img src="images/web/photos-new.png" width="180">

- **On battery** the display is showing the code: the page shows the photo that will take its place with "Send to the frame". Change photo, or "Choose this photo" on the page of a photo, picks another one in a few seconds, because the display is only drawn at the end. The other pages have Done, at the top, which does the same. The last page says that the display is about to change, and Back returns to the photos if the frame still answers.
- **On the USB cable** the display is showing the photo: Change photo redraws it, "Send to the frame" is on the page of each photo, and there is no Done.
- **The list** has the newest photos first. They are whole, so you see at once which ones are portrait and which ones landscape. The filters above it show only one folder, or only one orientation: tap the filter again to see all of them. It grows while you scroll, and asks only for the thumbnails that are on the screen: the card can hold thousands of photos.
- **Orientation:** the frame has to open the photos to know it. The first time it takes about 20 seconds for 800 photos, and the page says how many are left. Then the phone remembers it.
- **Adding:** choose the photos, up to 20 at a time. Before they leave you see them in a row: tap one to see how it will look and adjust it, as on the page of a photo already on the card. Add sends them all, Cancel sends none. The phone makes them smaller first: the shortest side becomes as long as the longest one of the display, so the photo is still good when you turn the frame. It also converts formats that the board cannot read, if the phone can open them. The date stays in the photo; where it was taken does not leave the phone. They go into the folder chosen on the Frame page, or into `Photo Frame`.
- **One photo:** how it will look, Send to the frame, Delete, and its own brightness, contrast, saturation, dithering and way of filling the screen. It shows its thumbnail at once, and a better copy when it arrives: from 3 seconds to 10 for the largest photos. Photos already prepared (`.pfr1`) stay as they are, and a date that is already on them is not written again.
- **The page of a pair** shows both photos one below the other, in the order they have on the display. Each has its thumbnail, its name, its own adjustments and Delete, and the preview shows the two together.
- **Two together:** two photos can share the screen every time, if at least one of them is turned the other way from the frame. The other one is cropped around its center to fill its half. Select them in the list and press Put together, or open one and press Choose the other photo: the ones that suit half a screen better come first. The first one chosen goes above, or on the left, and Swap them turns them round. The list marks them, and Separate undoes it. Photos already prepared cannot be put together, and the page says so.
- **Sending:** a line at the bottom stays on the screen until the last photo has arrived, with the percentage, and says when the frame is writing. If the frame can no longer be reached, the page notices in about 20 seconds.
- **Waiting:** the frame may need a few seconds to answer. Whatever was pressed shows at once that it is being done: a message at the bottom, with what was chosen already marked, a line under the small frame while a better copy of the photo arrives, a wheel next to what is still missing. Meanwhile the page does not ask for anything else, so that what people want comes before thumbnails and orientations.
- **Select:** to delete several photos together, or to put two of them together.

| If this happens | What you see |
|---|---|
| There are no photos | How to add them |
| The upload is interrupted | How many are missing, and Try again. Those that arrived stay |
| You choose more than 20 photos | How many you chose, and the choice between taking the first 20 and none |
| The phone cannot open a file | Its name. The other photos go on |
| You open a photo that someone else has just deleted | It is no longer on the frame |
| The SD card is full | To delete some. The photos that arrived stay |
| The SD card is missing | The same words as the display, Try again, or another source |
| Some photos can't be shown | How many, and a list with the reason and the remedy for each one |
| Low battery | To plug in the cable |

### From the phone

<img src="images/web/direct-empty.png" width="180"> <img src="images/web/direct-pick.png" width="180"> <img src="images/web/direct-new.png" width="180"> <img src="images/web/direct-sending.png" width="180"> <img src="images/web/direct.png" width="180">

With "Your phone" as the source, nothing changes by itself. What happens to the photos depends on the SD card.

**With the card**, all the photos sent from the phone stay there, in the folder `Photo Frame`, and the page shows them in a list like the one above. A single photo goes to the display as soon as it arrives; several go into the list, and you choose which one to show.

**Without the card**, the frame keeps only what it shows: one photo, or two that share the screen. There is no list.

- **Choosing:** with a single photo you go straight to how it will look. With several, up to 20, the page asks which one goes on the frame: tap one turned like the frame, or two turned the other way, which share the screen. "Only this one" sends one of these by itself. Two photos turned the other way skip this step. Back returns to the photos chosen.
- **A second photo:** a single photo turned the other way leaves half of the screen empty, or is cropped. "Add another photo" chooses a second one from the phone to share the screen with it, with the card too. The second one can also be turned like the frame: it is cropped to fill its half. Remove takes one of the two away.
- **Sending:** you can adjust each photo and swap the two. "Send to the frame" puts them on the display, also when it was showing the code, and they stay there until others take their place. The ones before are deleted only when the new ones are on the display, so if something goes wrong the frame does not remain empty.
- **Adjust this photo** is there as soon as the photos have left, also while the display is still changing. It opens the same page as for the photos of the card, without Delete and without choosing another photo to go with it.
- **The Frame page** does not show how often the photos change, nor their order.

| If this happens | What you see |
|---|---|
| You choose two photos that cannot share the screen | Which one goes on the frame |
| The upload is interrupted | Try again. The frame still shows the photo it had |

### On the network of the frame

Without the home Wi-Fi, Android opens the page in a window of its own ("Sign in to network"), which can do everything except open files. Meanwhile the browser uses the mobile data, because this network has no internet, so typing the address there does not work. When people choose the photos in that window, the page says so and "Open in the browser" goes to an address that Android does not know: Android then offers "Continue anyway via browser", which accepts the network and opens the page there. This is what its [source](https://android.googlesource.com/platform/packages/modules/CaptivePortalLogin/) does from version 11 on. Not tried yet on an iPhone.

A phone may also leave this network by itself, in favour of mobile data, while it is sending. The page then says to check the network and, if it happens again, to turn mobile data off until the photos have arrived.

### With Google Drive

<img src="images/web/photos-drive.png" width="180"> <img src="images/web/photos-drive-first.png" width="180">

The list shows the photos already on the frame, and the title says how many there are in the folder. The others arrive before their turn. Each photo can be adjusted, sent to the display or put together with another one, as on the SD card. Adding and deleting is done in Google Drive: there is a link to the folder.

| If this happens | What you see |
|---|---|
| The folder was just chosen | That the first photos are arriving |
| There are no photos in the folder | To add some from Google Drive. The frame finds them within an hour, or at once with the button |
| People did not sign in, or did not choose a folder | To do it, with the link |
| The sign-in expired, Drive does not answer or there is no WiFi | The reason and the remedy. The photos already on the frame stay in the list |

## Frame

<img src="images/web/frame.png" width="180"> <img src="images/web/frame-other.png" width="180"> <img src="images/web/frame-texts.png" width="180"> <img src="images/web/frame-bar.png" width="180">

All the [settings](SETTINGS.md), in eight rows. Changing the source does not change the display by itself: "Update now" shows a photo of the new one. Google Drive is always among the sources: as long as there is no folder, choosing it or pressing its link leads to [its page](#google-drive). Each row shows its current value without being opened. The small frame stays at the top while you scroll. Opening "Photos turned the other way" shows one of those photos as an example.

"When they change" goes from every 15 minutes to every week, or "Only manually": then the photo changes only with NEXT, or with "Change photo" on the Photos page. With "Your phone" as the source this row is disabled, because nothing changes until other photos are sent.

"Bar" has three choices: none, the status bar, or [the day and the weather](DEVICE_UX.md#the-day-and-the-weather). For the weather people look for their city by name and choose it from a list, because many have the same one. If the name has words that the weather service does not know, as in "Paris Texas", the page looks again without them and uses them to choose among the cities it finds. The temperatures start in °F for a city in a country that uses them, and in °C elsewhere: the setting is next to the position of the bar. The small frame shows the real forecast as soon as it has arrived. Until then, or without the home Wi-Fi, the page says why there is only the day. The name of the weather service is always below, as its license asks.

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

<img src="images/web/drive.png" width="180"> <img src="images/web/drive-folders.png" width="180"> <img src="images/web/drive-folder.png" width="180"> <img src="images/web/drive-expired.png" width="180">

People sign in to their own Drive, on Google's page: the password is never entered here, and the frame can only read. [How it works](GOOGLE_DRIVE.md).

- **Before leaving for Google** the page says what will happen there, in three steps. The second one is the warning that the app is not verified, where Google shows the name of the website instead of Photo Frame: without an explanation many people would stop.
- **Coming back** is automatic. If there is no folder yet, the page asks for it at once.
- **The folder:** you open one after the other, starting from My Drive or from those shared with you. Each one says how many photos it has, to recognise the right one. The photos in the folders inside it count too. My Drive as a whole cannot be chosen.
- **Photos:** how many there are in the folder, and how many are already on the frame. Show these photos makes Google Drive the source.
- **Check now** reads the folder again at once, and says how many more photos there are. Otherwise the frame does it every hour on the USB cable, and once a day on battery.
- **Sign out** tells Google too, and erases the photos that the frame had downloaded. Those in the Drive stay where they are.

| If this happens | What you see |
|---|---|
| You do not give the permission | That without it the frame cannot read the photos, and Sign in again |
| Google does not answer | To check that the Wi-Fi is connected to the internet |
| The frame restarted while you were on Google's page | To start again |
| The sign-in expires | The photos already downloaded keep changing. Sign in again: the folder is still the same |
| You sign out and Google does not answer | The frame has erased the access. To remove it from the Google Account too, with the link |
| The frame has no home Wi-Fi | To choose one |

## Information

<img src="images/web/info.png" width="180"> <img src="images/web/info-buttons.png" width="180">

At the top, "What the buttons on the frame do" opens a list with everything that can be done with NEXT and RST: how long to hold NEXT, the color of the LED when it is time to let go, and what it does when the display shows a message instead of a photo. It follows [the gestures of the frame](DEVICE_UX.md#buttons-and-led): change it together with them. The colors are missing if the LED is turned off, and a short press "draws the same photo again" when the photos [come from the phone](#from-the-phone) and there is no SD card.

Then problems, with code and time, then battery, memory, display and version. Under "Details for support" there is what the frame knows about itself: board, serial number, processor, memory, software, SD card, Wi-Fi signal, battery voltage, and why it started the last time. "Copy the details" puts everything in a text for those who help. The full reset is only explained: it is done [with the button](DEVICE_UX.md#7-erase-everything), in front of the frame.

## Limits

The frame cannot use https, so the code protects it from the others at home, not from someone who can record the traffic of the same network.
