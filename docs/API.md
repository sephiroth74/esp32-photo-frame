# HTTP interface of the frame

What the [web pages](WEB_UX.md) ask the frame, and what an app can ask too. The server is `firmware/src/network/web.cpp`; the JSON is written and read by `core/src/app/web_api.cpp`, tested in `core/tests/test_web.cpp`.

Everything is under `http://<address>/api/v1/`, in JSON. Any other path answers with the page. The address is the one on the Connect screen: a number, or `photoframe-a7.local`, where the last two characters differ for every frame. On the network created by the frame it is always `192.0.2.1`.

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
| `POST clock` | `{"time":1798800000}` | Seconds since 1970. Ignored if the frame already knows the time from the internet |
| `GET networks` | | `[{"name":"Home","bars":3,"open":false}]`, the strongest first. With `?again` it searches again, which takes a few seconds |
| `POST wifi` | `{"network":"Home","password":"…"}` | `202`, and it starts trying. `409` = it is already trying another one. Without `password`, or with an empty one, the network is open |
| `GET wifi` | | `{"state":"trying","network":"Home"}`. The states are below |
| `POST wifi/without` | | From now on the frame is used without home WiFi, and creates its own network when needed |
| `POST setup` | `{"home":true}` | Ends the first setup, with the network just tried or without. `409` = it was already over, or no network has been joined |
| `POST done` | | The phone has finished: the display goes back to the photos |

A body that cannot be read gets `400`, one larger than 4 KB `413`, a path that does not exist `404`.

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
  "features": { "card": true, "internal": false, "drive": false, "led": true },
  "battery": { "percent": 93 },
  "cable": true,
  "clock": true,
  "wifi": { "network": "Home", "bars": 3, "lost": false, "own": false },
  "card": { "present": true },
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
| `memory` | Internal memory, in bytes |
| `settings` | All of them, as in [SETTINGS.md](SETTINGS.md) |
