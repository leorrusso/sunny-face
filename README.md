# Sunny Face (ESP32-S3)

<p align="center">
  <img src="docs/media/sunny-face.jpg" alt="Sunny Face: a round ESP32-S3 display on a stand, showing Sunny's two white eyes and the weekly usage ring" width="420">
</p>

Sunny's face is firmware for a [Waveshare ESP32-S3-Touch-LCD-1.28](https://www.waveshare.com/wiki/ESP32-S3-Touch-LCD-1.28) board (round 1.28" touch display, accelerometer, Wi-Fi), plus a small Python state/notification server and an n8n example workflow. The display shows animated expressions, a watch face, tilt-controlled balls, a weekly Grok Bot usage ring, the weather forecast, and notifications (email, Teams, or Grok Bot). The board polls the server over the network, receives new firmware over OTA, and acknowledges alerts with a tap.

The server is a Flask-less Python app (standard library only, `http.server`), meant to run in a container (Docker, Coolify, or similar).

Wi-Fi, the server URL, and access tokens stay in the board's NVS (captive portal), not in this repository. For local experiments you can copy [`firmware/include/config.example.h`](firmware/include/config.example.h) to `firmware/include/config.h`; that file is gitignored.

The detailed manual is in [`MANUAL.md`](MANUAL.md). This README summarizes the project, the architecture, how to build, and how to test, **without passwords, tokens, or secret URLs**. Licensed under the MIT License (see [`LICENSE`](LICENSE)).

> **Language note:** the documentation is in English, but the device UI is in Portuguese (for example the date on the watch face, `qua, 18 nov`, the weather labels, and status messages such as "buscando o tempo...").

## Demo

<p align="center">
  <img src="docs/media/demo-screens.gif" alt="Demo: tilt balls, watch face, weather forecast, and Sunny's eyes" width="300">
</p>

The demo goes through the tilt-controlled balls, the watch face, the weather forecast, and the eyes. Full-quality video (MP4, 1.7 MB): [`docs/media/demo-screens.mp4`](docs/media/demo-screens.mp4).

## Architecture

```
Gmail / Teams / Grokbot
        │
        ▼
      n8n  ──POST /notify──►  server (queue)
                                │
                     GET /state (every 3 s)
                                │
                                ▼
                     ESP32-S3 (notification screen)
                                │
                     tap / timeout / swipe
                                ▼
                           POST /notify/ack

Tap on the watch face ──GET /weather──► server (Open-Meteo, ~10 min cache)
```

1. An n8n workflow (or a `curl` / the `sunny-face --notify` CLI) sends `POST /notify` to the server.
2. The server stores the alert in a queue (up to 10 items, with priority and `dedup_key`).
3. The board polls `GET /state` every 3 s; if there is a `notify`, it opens the notification screen (icon + title + text, time ring).
4. A tap (or the end of `ttl_s`) sends `POST /notify/ack`, and the next item in the queue appears.

**Forecast gesture (0.8.1):** a stationary **double tap** on the **watch face** opens the weather screen. A single tap on the watch face no longer opens it (since 0.7.0 one tap was enough, but it got mixed up with other gestures). The second tap must start within 400 ms of releasing the first and within 60 px of it, the same criterion as the usage double tap on the face. It does not send `POST /tap` and does not trigger a reaction. Tapping the face (reaction), double-tapping the face (refresh usage), tapping a notification (ack), and swiping horizontally (switch face/watch) stay the same. Another tap after half a second, or about 20 s, returns to the watch face. Swiping while the weather is on screen only closes the forecast and stays on the watch face; it does not open the balls. You need to swipe again, vertically, to reach them.

**Balls gesture (0.8.0):** with the **face** or the **watch face** on screen, a **vertical** swipe (up or down) opens the fourth screen. The criterion is the same as the horizontal swipe: more than 60 px, more vertical than horizontal, in less than 0.9 s. The horizontal swipe **still only switches** between face and watch, in both directions. On the balls screen, another swipe, horizontal or vertical, returns to the screen you came from (after a reboot on the balls screen, it returns to the watch face). That swipe does not count as a tap: no reaction and no `POST /tap`.

On screen, a few colored balls roll around inside the circle as the board tilts (QMI8658 accelerometer, which was not enabled until 0.7.0). The time `HH:MM` sits in the middle, in the same style as the watch face (colon in the accent color). Since **0.8.1**, tilting the board, without shaking it, makes the balls slide toward the side that went down; in 0.8.0 gravity was rotated 90° (held upright, the balls went to the right). Shaking still scatters them. While the backlight is on, the accelerometer is read continuously on this screen; once the balls have settled the physics stops, and any change in tilt (~1°) wakes it up in the same frame. Tapping this screen does nothing. Holding for 4 s still opens the portal. The last screen, including the balls, is saved and comes back after a reboot. A new message or a remote reaction still brings the face on top and then gives the balls back.

**Sleep mode (0.8.2):** after **1 minute** without a touch and without significant movement of the board, the brightness fades smoothly (~0.7 s) to a very low level (`BL_SLEEP`, currently 18 out of 255; `BACKLIGHT_IDLE_MS` and `BL_SLEEP` are at the top of `firmware/src/main.cpp`) and the sleeping face appears: closed eyes, slow breathing, and a discreet `zZz`, on a nearly black background so it does not light up the room. The NTP clock, `GET /state` every 3 s, and OTA keep running. The sleeping face is redrawn at about 10 fps. If `BL_SLEEP` is `0`, the backlight turns off completely and drawing stops, as an option.

It wakes up, returning to brightness 200 and to the screen that was showing (face, watch, or balls), with:

- **A tap.** The contact that wakes it does not trigger a reaction, does not send `POST /tap`, does not open the forecast, does not acknowledge a notification, and does not count as a swipe. Release and tap again for the action. Holding for 4 s still opens the portal, on the next touch, not this one.
- **A new notification** (`notify` in `/state`). It also restarts the minute if the board was already awake, to give time to read it.
- **Picking up or moving the board.** The gyroscope stays off. The accelerometer stays on all the time (tens of µA, one reading every 120 ms, little compared to the LED). The resting pose is the reference: about 14° away from it, in two readings, or a 0.5 g jolt, counts. The noise with the board still on the table is around 3° and does not wake it. A slow pickup also counts, because the tilt adds up until it passes 14°. A pose that has already passed that and stays still for about 0.6 s becomes the new reference (otherwise the board would never sleep in your hand). A smaller deviation, held still for about 8 s, also becomes the reference, so a series of small nudges does not end up waking it. A very slow slide at constant speed, without tilting and without a jolt, may not count: an accelerometer does not measure velocity. Without the QMI8658, touch and notifications still wake it. Shaking while asleep only wakes it; the balls scatter when the board is awake.

The `sleeping` expression sent by the server (lowered eyes and `zZ` in the accent color, in the normal theme) is not this sleeping face: sleep mode does not change the saved expression. The portal, "Falta a URL" (missing URL), and OTA stay at normal brightness.

Wi-Fi, the server URL, and the token **are not in the code**. The board opens a captive portal (`Sunny-XXXX`, `http://192.168.4.1`) the first time. See the template in [`firmware/include/config.example.h`](firmware/include/config.example.h); the real `config.h` is in `.gitignore`.

## Folders

| Path | Contents |
| --- | --- |
| `firmware/` | PlatformIO (env `sunny-face`), sources, `tools/` (`release.sh`, `preview_notify.py`, `preview.py`, `gen_crt_bundle.py`) |
| `server/` | `app.py`, tests, `Dockerfile` |
| `n8n/` | Gmail → `/notify` workflow, README, and 0.6.0 test log |
| `docs/media/` | Photo and demo video used in this README |
| `.github/workflows/firmware-ota.yml` | CI: builds and, if secrets are set, publishes + OTA |

**Not versioned** (see `.gitignore`): `flash/` and any `*.bin` (including the 0.6.0 firmware), `backup/`, `.env`, `.secrets`, `firmware/.pio/`, and the PNG previews in `preview/` (generate them with `firmware/tools/preview.py` and `firmware/tools/preview_notify.py`). The `firmware/data/cert/x509_crt_bundle.bin` bundle is also generated at build time.

## Server endpoints

All require `Authorization: Bearer <TOKEN>`, except `/health` (open). The base URL is the value configured on the board / in the secrets (`<SERVER_URL>`).

| Method | Path | Purpose |
| --- | --- | --- |
| `GET` | `/health` | Process health |
| `GET`/`POST` | `/state` | Face state (expression, text, usage, `notify`, firmware) |
| `POST` | `/tap` | Tap from the board; `event=usage_refresh` on double tap |
| `POST` | `/notify` | Enqueue an alert (`source`, `title`, `text`, `ttl_s`, `priority`, `dedup_key`) |
| `GET` | `/notify` | Queue + latest acknowledgements |
| `POST` | `/notify/ack` | Acknowledge (`id`, `reason`: `tap` \| `timeout` \| `swipe`) |
| `POST` | `/notify/clear` | Clear the queue |
| `POST` | `/notify/token` | Generate (or `{"clear":true}` to delete) a **restricted token** that can only create alerts; use it in n8n |
| `GET` | `/firmware` | Versions, published version, boards |
| `POST` | `/firmware/upload?version=a.b.c&publish=1&sha256=...` | Upload the app `.bin` (`octet-stream` body) |
| `POST` | `/firmware/publish` | Publish an already uploaded version |
| `POST` | `/ota` | Ask the board to check for firmware now |
| `GET`/`POST` | `/usage`, `/usage/refresh` | Weekly usage ring |
| `GET` | `/weather` | On-demand forecast (short cache; the board asks when it opens the screen) |

On the box, the `sunny-face` helper talks to these same endpoints (`--publish`, `--ota`, `--notify`, `--get`, `--usage`, …), reading `SUNNY_FACE_URL` and `SUNNY_FACE_TOKEN` from the environment.

### Forecast (`GET /weather`)

Same authentication as `GET /state` (the restricted `/notify` token does **not** work). The board calls it when you double-tap the watch face; the server fetches right away and caches the response for `WEATHER_CACHE_S` (default 600 s, 10 min) so it does not hammer the API. There is no polling and no n8n workflow.

| Variable | Default | Purpose |
| --- | --- | --- |
| `WEATHER_LAT` | `-23.6036` | Latitude (Cotia, SP) |
| `WEATHER_LON` | `-46.9192` | Longitude (Cotia, SP) |
| `WEATHER_PROVIDER` | `open-meteo` | `open-meteo` (no key) or `openweather` |
| `OPENWEATHER_API_KEY` | empty | Only if the provider is `openweather`. Never in git |
| `WEATHER_PLACE` | `Cotia` | Short name returned in the JSON |
| `WEATHER_TIMEZONE` | `America/Sao_Paulo` | Local day for Open-Meteo (min/max) |
| `WEATHER_CACHE_S` | `600` | In-memory cache, 0–3600 s. `0` disables it |

The response (example) is small, for the board:

```json
{"ok":true,"temp":26,"temp_min":18,"temp_max":30,"condition":"storm","label":"Tempestade","place":"Cotia","provider":"open-meteo","cached":false}
```

`condition` is one of: `clear` (Sol), `partly` (Sol e nuvens), `cloudy` (Nublado), `fog` (Neblina), `drizzle` (Garoa), `rain` (Chuva), `snow` (Neve), `storm` (Tempestade). The `label` is shown on the device in Portuguese. Open-Meteo WMO codes and OpenWeather ids are mapped to this set. With Open-Meteo, min/max are for the day; with OpenWeather they come from `main.temp_min` / `temp_max` of the current weather. If the OpenWeather key is missing, the response is `503` with `error: openweather_key_missing`. Unknown provider: `400`. API down: `502` with `error: weather_unavailable`; the board shows "sem previsão agora" (also while the running server does not have this endpoint yet).

## Build and flash

Requirements: Python 3, [PlatformIO](https://platformio.org/) (`pip install platformio cryptography`).

```bash
# CA bundle (the .bin is not in git)
python firmware/tools/gen_crt_bundle.py -i firmware/tools/cacrt_all.pem
mkdir -p firmware/data/cert
mv x509_crt_bundle firmware/data/cert/x509_crt_bundle.bin

cd firmware
pio run
# app binary: .pio/build/sunny-face/firmware.bin
```

The version is `-DSUNNY_FW_VERSION` in `firmware/platformio.ini` (currently `0.8.2`), with a fallback in `firmware/VERSION`.

### OTA (recommended if the board already has Wi-Fi)

With the helper, after building:

```bash
sunny-face --publish firmware/.pio/build/sunny-face/firmware.bin 0.8.2
sunny-face --ota
```

`--publish` only accepts an ESP32 app (magic byte `0xE9`) that contains the version string. The board picks up the published version on the next poll (or immediately after `--ota`).

### Flash over USB

Update (preserves Wi-Fi / URL / token in NVS):

```bash
# app at 0x10000; boot_app0.bin at 0xE000 (comes from the Arduino-ESP32 package)
esptool --chip esp32s3 --baud 921600 write-flash \
  0xE000 boot_app0.bin \
  0x10000 firmware/.pio/build/sunny-face/firmware.bin
```

`boot_app0.bin` is at `~/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin` after the first `pio run`. The `firmware/tools/release.sh <a.b.c>` script changes the version, builds, and also produces the *merged* image (first flash at `0x0`, which erases NVS). Since the bins are not in git, generate them locally before using esptool-js or `release.sh`.

## Test a notification

Replace the placeholders. The restricted token (`POST /notify/token`) can only create alerts; the main token works for everything.

```bash
curl -X POST <SERVER_URL>/notify \
  -H "Authorization: Bearer <NOTIFY_TOKEN>" \
  -H "Content-Type: application/json" \
  -d '{"source":"email","title":"Test","text":"Hello from the queue","ttl_s":20}'
```

The board should show the alert within 3 s. A tap closes it and sends the ack. Server tests (no board): `python3 -m unittest server/test_app.py` (a case that uses `flash/*.bin` is skipped if the file does not exist).

The n8n workflow is in `n8n/sunny-notify-email-gmail.workflow.json` (credential only by the name `Gmail account`; URL `<SERVER_URL>/notify`; header `Authorization: Bearer <NOTIFY_TOKEN>`). Import it into n8n, fill in the placeholders, and activate it. Details in [`n8n/README.md`](n8n/README.md).

## GitHub Actions (firmware → OTA)

The [`.github/workflows/firmware-ota.yml`](.github/workflows/firmware-ota.yml) workflow runs on a **push to `main` that changes `firmware/**`** and also via **workflow_dispatch**.

1. Generates the certificate bundle, builds with PlatformIO, and attaches `sunny-rosto-<version>-app.bin` as an artifact.
2. **If** the `SUNNY_FACE_URL` and `SUNNY_FACE_TOKEN` secrets exist, it checks `GET /firmware`. Only then does it do the same as `sunny-face --publish` + `--ota` (`POST /firmware/upload?version=…&publish=1&sha256=…` and `POST /ota`), and **only if that version does not exist yet** on the server.
3. **Without the secrets**, the job only builds and finishes successfully; it does not fail.

The secrets **are not created by this repository**. Add them yourself under **Settings → Secrets and variables → Actions**:

- **Secret** `SUNNY_FACE_URL`: base URL of the server, without a trailing slash (the same value as `<SERVER_URL>`).
- **Secret** `SUNNY_FACE_TOKEN`: the main server token (the one for publishing/OTA, not the restricted `/notify` one).

### How to turn off auto-OTA

- Create the repository **variable** `AUTO_OTA` with the value `false`. On pushes, the workflow keeps building and attaching the artifact, but it does not publish or trigger OTA.
- Or use only **workflow_dispatch** (Actions → Firmware OTA → Run workflow) and leave `publish_ota` unchecked to only build. Check `publish_ota` when you want to publish manually (it still requires both secrets and a new version).

## Completed milestones

- **0.3.x**: OTA with bootloader rollback, upload/publish on the server.
- **0.4.0**: watch face, switched with a swipe gesture.
- **0.5.0**: weekly usage ring on the face, double tap → refresh via the routine's webhook.
- **0.6.0** (2026-11-19, America/Sao_Paulo): notification screen, `/notify` endpoints, firmware flashed to the board over OTA, server with `/notify` redeployed on Coolify.
- **0.7.0**: third screen: weather forecast. A tap on the watch face requested `GET /weather` (Open-Meteo in Cotia, 10 min cache). The server needs to be redeployed for the endpoint to exist; until then the board shows "sem previsão agora".
- **0.8.0**: fourth screen: balls that roll with the tilt (QMI8658). Vertical swipe from the face or the watch face; another swipe goes back. The horizontal swipe between face and watch does not change.
- **0.8.1**: QMI8658 axes aligned with the screen (0.8.0 sent gravity 90° to the side) and tilting wakes the balls immediately. On the watch face, the forecast opens with a double tap; a single tap no longer opens it.
- **0.8.2**: sleep mode after 1 min without a touch and without significant movement: very low brightness (smooth fade) and a sleeping face (closed eyes, slow breathing, `zZz`). It wakes with a tap (that tap does not trigger an action), a new notification, or when the board is moved, back to brightness 200 and the previous screen. NTP, polling, and OTA keep running. `BL_SLEEP = 0` turns the backlight off completely.

## Open items

- Confirm the real **email → n8n → /notify → board** flow.
- **Microsoft Teams** credential in n8n, if you want Teams alerts.
- LiPo battery, soldering the MS4030 microphone, SG90 servos (optional, body).
- OV2640 camera (optional, for the body) not integrated yet.

## License and origins

The code in this repository is under the [MIT License](LICENSE), Copyright (c) 2026 Leonardo Russo. The firmware uses LovyanGFX, WiFiManager, and ArduinoJson; the certificate generator is the Espressif utility (Apache 2.0).
