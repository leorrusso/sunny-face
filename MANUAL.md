# Sunny Face (round Waveshare ESP32-S3-Touch-LCD-1.28 board)

This is the firmware for Sunny's "face": two animated eyes that blink on their own and change expression (idle, happy, thinking, listening, talking, sleeping, sad). There is no speaker yet, so what she "would say" appears as text below the eyes.


> **In this repository:** the PNG previews (`preview/*.png`) and the binaries in `flash/` (including the 0.6.0 firmware) **are not versioned**. Generate the previews with `firmware/tools/preview.py` and `firmware/tools/preview_notify.py`. Build the firmware with PlatformIO (see README.md). `boot_app0.bin` comes from the Arduino-ESP32 package at flash time.
Preview of all expressions: `preview/todas.png` (one image per expression in the same folder).

The device UI is in Portuguese. On-screen messages are quoted here as they appear, with an English translation in parentheses.

## 1. Flash the board (nothing to install)

There are two files in `flash/`:

- **`sunny-rosto-<version>-app.bin`**: the program only, goes at offset **0x10000**. Use this to **update** a board that is already configured: Wi-Fi, the URL, and the token (NVS partition, 0x9000–0xE000) stay intact.
- **`sunny-rosto-<version>-merged.bin`**: full image (bootloader + partition table + boot_app0 + program), goes at offset **0x0**. Use it for the first flash. Even without "Erase all", this file **erases the saved configuration**, because the NVS region in the file is filled with 0xFF.

**Update (recommended if Wi-Fi is already configured)**

1. Connect the board to the computer with a USB-C cable (it must be a data cable, not charge-only). If the board does not show up, hold **BOOT** while plugging in the cable (or hold BOOT, press and release **RESET**, then release BOOT).
2. In **Chrome or Edge on the computer**, open the official Espressif page: https://espressif.github.io/esptool-js/
3. Click **Connect** and choose the port (something like "USB Single Serial" or "CH343").
4. **Do not check Erase all**; that erases the Wi-Fi and the token.
5. In **Flash Address** enter `0x10000`, choose `sunny-rosto-app.bin`, and click **Program**.
6. When it finishes, press the board's **RESET** button (or unplug and replug the cable).

**Option with the "Gravar a Sunny" button:** the `flash/` folder has `index.html` + `manifest.json` in the ESP Web Tools format. That page flashes **only the program at 0x10000** (it does not erase Wi-Fi). It only works when served over HTTPS (or on localhost). Again, do not choose to erase everything.

**First flash (or to start from scratch)**

In esptool-js, Flash Address `0x0`, file `sunny-rosto-merged.bin`. Then configure Wi-Fi again in the portal.

**Command-line option** (if you already have Python):

```
pip install esptool
# update, preserves Wi-Fi / URL / token:
esptool --chip esp32s3 --baud 921600 write-flash 0x10000 sunny-rosto-app.bin
# first flash (erases NVS):
esptool --chip esp32s3 --baud 921600 write-flash 0x0 sunny-rosto-merged.bin
```

(older esptool versions use `esptool.py ... write_flash` instead of `write-flash`)

If the board is not recognized: hold the **BOOT** button, press and release **RESET**, then release BOOT and try again.
On Windows you may need the CH343 driver (Waveshare points to it in their wiki).

## 2. Configure Wi-Fi (first time only)

1. When powered on without saved Wi-Fi, the screen shows **"Wi-Fi: conecte em Sunny-XXXX"** ("Wi-Fi: connect to Sunny-XXXX").
2. On your phone, join the **Sunny-XXXX** Wi-Fi network (it is open, no password). The configuration page opens by itself;
   if it does not, go to `http://192.168.4.1`.
3. Tap **Configure WiFi**, choose your home network, type its password, and fill in:
   - **Base URL of the endpoint**: for example `<SERVER_URL>` (the fallback address, if any, still applies). Leave it empty to keep the URL already saved.
   - **Token**: the endpoint access key. Leave it empty to keep the one already saved; type `-` to delete it.
4. Save. The board reconnects and starts using your network.

Everything is stored in the board's own memory; nothing is written in the code.
To change it later: **hold your finger on the screen for 4 seconds** and the Sunny-XXXX portal opens again (it stays open for up to 10 minutes).

## 3. How it behaves

- **Quick tap on the screen**: it reacts (~2.6 s) and notifies the server (`POST /tap`). Since 0.4.0 the reaction happens when you lift your finger (or after 220 ms of holding still), so it is not confused with a swipe. Each tap changes the reaction, in this order: `happy`, `surprised`, `giggle`, `wink`, `hearts`, `dizzy`, `tongue`, `angry`, `yawn` (and it starts over). Holding for 4 s still opens the portal (the reaction does not interfere with that gesture).
- **No internet or server down**: it goes back to the neutral face and a crossed-out Wi-Fi icon appears at the top.
- **No URL configured**: it shows "Falta a URL. Segure 4s p/ configurar" ("Missing URL. Hold 4s to configure").
- It asks the server for the state every 3 seconds (`GET /state`), including an optional `config` object (color, theme, clock, and remote reaction). Changes take effect on the next poll, without flashing the board again.
- **Swipe sideways (left or right)** switches the face to the **watch face**; swipe again to go back to the face. The switch slides (~0.3 s). The last selected screen is saved and comes back after a reboot. A swipe does not count as a tap (no reaction, no `POST /tap`) and does not open the portal.
- **Swipe up or down** (since 0.8.0), on the face or the watch face, opens the **balls** screen. The criterion is the same as the sideways swipe: more than 60 px, more vertical than horizontal, in less than 0.9 s. On the balls screen, another swipe (any direction) returns to the previous screen. A tap there does not react and does not send `POST /tap`. Tilting the board makes the balls roll (accelerometer); shaking scatters them. The time `HH:MM` stays in the center. Details in section 11.
- **Watch face** (since 0.4.0): large time `HH:MM` (colon in the accent color, pulsing every second), a seconds ring running smoothly around the edge with a small dot at the tip, 12 hour marks, weekday and date in pt-BR (`qua, 18 nov`), Sunny's tiny eyes at the top (they follow the server's expression and blink), and a Wi-Fi icon at the bottom (accent color = online, gray = connecting, crossed out = offline). It follows the light/dark theme and the accent color from `config`. Before NTP time is available: `--:--` and "acertando a hora..." ("setting the time...").
  - **New message** (`text` different from the last one) while on the watch face or the balls: the face appears by itself to show the full caption, for up to 15 s (minimum 4 s; it returns earlier if the text disappears/expires) and then slides back. If the text is still valid, the watch face shows one line of it below the date.
  - **Remote reaction** (`config.reaction`) on the watch face or the balls: the face appears, plays the reaction, and returns (~2.8 s).
  - **Double tap on the watch face** (since 0.8.1; in 0.7.0 and 0.8.0 it was a single tap) opens the weather forecast. A single tap on the watch face opens nothing and does not send `/tap`. The second tap starts within 400 ms of releasing the first, within 60 px. It does not interfere with tapping the face, the usage double tap, the notification ack, or swiping. Holding still for 4 s still opens the portal.
  - **Sleep mode** (since 0.8.2): after 1 min without a touch and without moving the board, the brightness drops a lot and the sleeping face appears. Details in section 12.
  - The portal, "Falta a URL", and OTA updates always appear on the face.
  - Previews: `preview/watch_light.png`, `preview/watch_dark.png`, `preview/watch_recado.png`, `preview/watch_offline.png` (sheet: `preview/watch.png`).
- Reaction preview: `preview/reacoes.png`. Dark theme: `preview/todas_dark.png` and `preview/reacoes_dark.png`.
- **Weekly usage ring** (since 0.5.0, face only): a thin ring at the edge (radius 114–118) showing the % of weekly Grok Bot usage, filling clockwise from the top. Accent color below 75%, amber (`#F59E0B`) from 75 to 90%, red (`#EF4444`) from 90%, over a discreet track. A small "8%" appears at the bottom (y 210; y 196 when the clock is on) only when there is no caption. No data from the server or offline: no ring. During OTA the progress ring takes its place.
  - **Double tap on the face** (2nd tap starting within 400 ms of releasing the 1st, within 60 px of it) requests a new reading: it sends `POST /tap` with `"event":"usage_refresh"`. The 1st tap reacts normally (no delay); the 2nd does not react. While updating, the ring "breathes", a comet runs along the track, and "atualizando uso..." ("updating usage...") appears (until the server receives the new `/usage`, at most 5 min). If the server refuses: "uso: tente em N min" ("usage: try again in N min", 10 min limit), "uso: falta o webhook" ("usage: webhook missing"), or "uso: sem resposta" ("usage: no response") for 3.5 s. A triple tap does not become two requests.
  - Swipe, watch face, 4 s hold, and OTA did not change. The watch face does not show the % (it would look cluttered).
  - Previews: `preview/usage_ring.png` (sheet), `preview/usage_ring_light.png`, `preview/usage_ring_dark.png`.

## 4. Wiring the MS4030 microphone (not enabled in the firmware yet)

The microphone goes on the board's small 6-pin connector (SH1.0). The free pins are 15, 16, 17, 18, 21, and 33.

| Microphone | Board |
|---|---|
| VDD | 3V3 (never 5 V) |
| GND | GND |
| SCK | GPIO15 |
| WS | GPIO16 |
| SD | GPIO17 |
| L/R (if present) | GND |

Check the physical order of the connector wires against Waveshare's silkscreen or schematic before connecting.
GPIO 18 and 21 are left for the two SG90 servos, and GPIO 33 is free. You cannot connect the microphone, 2 servos, **and** the 6-key keypad at the same time on these pins (unless the keypad is USB or I2C).
The servos need a separate 5 V supply (with GND tied together), not the board's 3V3.

## 5. What the server (VPS) needs to provide: specification

Base URL configured on the board, for example `<SERVER_URL>` (the fallback address, if any, still applies). With it the board calls:

**`GET {base}/state`**, about every 3 s
- Headers sent: `Authorization: Bearer <token>` (if any), `Accept: application/json`, `X-Sunny-Device: Sunny-XXXX`
- `200` response with JSON (up to 4 KB):

```json
{
  "expression": "happy",
  "text": "Oi Leo! Seu DAS vence dia 20.",
  "until": 1763500000,
  "config": {
    "accent": "#7C5CFF",
    "theme": "light",
    "clock": false,
    "reaction": { "name": "dizzy", "id": 1 }
  }
}
```

- `expression`: `idle`, `happy`, `thinking`, `listening`, `talking`, `sleeping`, `sad`
  (also accepts the Portuguese aliases `neutro`, `feliz`, `pensando`, `ouvindo`, `falando`, `dormindo`, `triste`). An unknown value becomes `idle`.
- `usage` (since the server of 2026-11-18; the board uses it from 0.5.0):
  `{"pct": 8.2, "resets_at": 1795612020, "updated_at": 1795049923, "refreshing": false}`. `pct` is `null` if no reading
  has ever been received. Dates are in seconds since 1970.
- `text` (optional): a short sentence, up to ~40 characters (the rest is cut with "...").
- `until` (optional): until when this expression is valid. It can be a number (seconds since 1970, milliseconds accepted)
  or ISO text in UTC, e.g. `"2026-11-18T19:30:00Z"`. After that the board goes back to `idle` with no text.
- `config` (optional): appearance settings and remote reactions, applied live on the next poll (~3 s), without reflashing the board.
  The whole object and each field are optional. An omitted field **keeps the last value** (at boot: `accent` `#7C3AED`,
  `theme` `"light"`, `clock` `false`, no reaction). To go back to the default, send the default value explicitly.
  - `accent`: accent color in hex, `"#RRGGBB"` or `"RRGGBB"` (e.g. `"#7C5CFF"`). Invalid values are ignored.
  - `theme`: `"light"` (off-white background, current drawing) or `"dark"` (nearly black background, light strokes).
    Also accepts `"escuro"`. Other values become `light`. Comparison is case-insensitive.
  - `clock`: `true` or `false` (also accepts `1`/`0`). If `true`, it shows the current time as a very small `HH:MM`
    at the bottom of the screen, **only in the `idle` expression and when there is no caption**. The clock uses NTP (`pool.ntp.org`,
    `time.google.com`) with time zone `<-03>3` (America/Sao_Paulo, UTC−3, no daylight saving time).
  - `reaction`: object `{"name": "<reaction>", "id": <integer>}`. When the `id` **changes** compared to the last one
    seen, the board plays that reaction once (~2.6 s) and then goes back to the server's state. The `id` is only a
    trigger counter (it is not the reaction index). The same `id` in later polls does not repeat. In the first
    state after power-on, the `id` is only recorded, without playing (so the last one is not repeated at boot).
    An unknown `name` is ignored (the `id` is still consumed, so it does not keep retrying).
    Official names: `happy`, `surprised`, `giggle`, `wink`, `hearts`, `dizzy`, `tongue`, `angry`, `yawn`.
  - `view` (optional, since 0.4.0): `"face"` or `"watch"` (also `"relogio"`). It only applies when the value **changes**
    compared to the last one seen (the first one after power-on is only recorded), so it does not fight with a manual swipe.
    The current server does not send this field; the board works without it.
    Portuguese aliases also work for reactions: `feliz`, `surpresa`, `risadinha`, `piscadela`, `amor`/`coracao`/`love`,
    `tontinha`/`espiral`, `lingua`, `brava`/`puff`/`raiva`, `bocejo`.
- Any response other than 200, invalid JSON, or a delay over 2.5 s counts as a failure; 2 failures in a row = offline mode.

**`POST {base}/tap`**, when the screen is tapped
- Same headers + `Content-Type: application/json`
- Body: `{"event":"tap","x":120,"y":98,"device":"Sunny-XXXX","uptime_ms":123456}`
- The response is ignored.

Requirements: HTTPS with a normal public certificate (Let's Encrypt works; the board verifies the certificate against the embedded
Mozilla authority list). `http://` also works, but only use it on a local network. The server should reject
requests without the right token (401).

## 6. For people working on the code

- PlatformIO project in `firmware/` (arduino-esp32 2.0.17, LovyanGFX, WiFiManager, ArduinoJson).
- Build: `pio run` inside `firmware/`. Generate the previews: `python3 firmware/tools/preview.py preview`.
- The drawing lives in `firmware/src/face.cpp`; `firmware/tools/preview.py` copies the same measurements (if you change one, change the other). The forecast is in `firmware/src/weather_view.cpp`.
- Preview of the tap reactions: `preview/reacoes.png`. Dark theme: `preview/todas_dark.png`.
- Swipe gesture (0.4.0, `src/main.cpp`): tracks the start/end of the finger (|dx| ≥ 60 px, |dx| > 1.5·|dy|, < 900 ms);
  reinforced by the CST816S gesture register (0x01: 0x03/0x04 left/right, only counts if it changed during the
  touch and |dx| ≥ 25 px). Tap = movement ≤ 28 px and < 800 ms. The selected screen is saved in NVS `sunny-ui/view`.
- Watch face in `Face::drawWatch` (`src/face.cpp`), mirrored in `watch_frame` of `tools/preview.py`. The transition uses
  a second sprite in PSRAM (a copy of the last frame); without PSRAM the switch is instant.
- QEMU test: build with `-DSUNNY_QEMU` (disables the backlight PWM, which QEMU does not emulate).
- Microphone: `firmware/include/mic_placeholder.h` (documentation and pin reservation only).
- The root certificate list is in `firmware/data/cert/x509_crt_bundle.bin` (generated by `firmware/tools/gen_crt_bundle.py` from Espressif's `cacrt_all.pem`).

## 7. Over-the-air update (OTA), since 0.3.0

- The server announces the published version inside `GET /state`: `"firmware": {"id": n, "version", "size", "sha256", "url"}`
  (also in `GET /firmware/latest`). The board sends its own version in the `X-Sunny-FW` header on every request
  (and in the `fw` field of `/tap`).
- The board checks on the first state after power-on, every 10 minutes, and immediately when the `id` changes (**Update now** button
  on the page, or `sunny-face --ota`). It only installs a version **greater** than the current one (a.b.c).
- Download over HTTPS with the token, written directly to the free partition (app0/app1, 6400K each). It only switches the boot
  partition if the size and SHA-256 match and `Update.end()` validates the image. On screen: "thinking" face,
  "Atualizando... NN%" ("Updating... NN%"), and a progress ring. Then it reboots.
- **Real rollback (bootloader):** arduino-esp32 2.0.17 already ships with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`
  and its bootloader has this logic (tested in QEMU: a new image boots as `PENDING_VERIFY`, a reboot without validating
  goes back to the previous one, and it is marked invalid). The firmware overrides `verifyRollbackLater()` and only marks
  the image as valid after the screen has started **and** a `GET /state` succeeded. If that does not happen within 3 min (outside the portal),
  it requests the rollback itself. The version that was rolled back to is marked as bad (it does not retry on its own; the button forces it).
- Status goes to `POST /firmware/status`: `downloading`, `installed`, `ok`, `failed`, `rolled_back`, `up_to_date`, `skipped`.
- **Careful when flashing over USB after an OTA:** if the board is running from `app1`, flashing only at `0x10000`
  changes nothing (boot stays on app1). In that case also flash `flash/boot_app0.bin` at `0xE000` (resets the
  partition choice without erasing Wi-Fi/token), together with the app at `0x10000`.

**Publish a new version**

```
firmware/tools/release.sh 0.3.1                 # builds and generates flash/sunny-rosto-0.3.1-app.bin
sunny-face --publish flash/sunny-rosto-0.3.1-app.bin 0.3.1      # uploads and publishes (the board picks it up within 10 min)
sunny-face --publish <bin> <version> --no-publish               # uploads only; publish later with --release <version>
sunny-face --ota                                                # ask the board to check now
sunny-face --fw                                                 # versions, boards, and latest OTA status
```

The server rejects a binary without the 0xE9 magic byte, larger than 6400K, or that does not contain the version string.
It keeps the last 6 versions in `/data/firmware`.

**Server deploy (Coolify, app `sunny-face`):** the `server/Dockerfile` in this repository copies `app.py` directly (`COPY app.py /app/app.py`). The deploy is done manually in Coolify; pushing to the repository does not deploy by itself unless Coolify is configured to build from git. The `/data` volume is preserved; backups go to `backup/data-before-*.tgz`.

## 8. Weekly usage (ring on the face), since 0.5.0

Server (all with `Authorization: Bearer <token>`):

- `POST /usage` `{"pct": 8.2, "resets_at": "2026-11-25T10:07:00-03:00", "updated_at": <optional>}` saves to
  `/data/usage.json`. Dates: ISO 8601 (without a zone = Brasília) or epoch (s or ms). Omitting `resets_at` keeps the previous one;
  omitting `updated_at` = now. Ends the "updating" state.
- `GET /usage` → usage, `next_refresh_at`, webhook status (`configured`, header name, and format; **never**
  the URL or the key), and the last 20 webhook calls (HTTP status, time, origin, response snippet without secrets).
- `POST /usage/refresh` (**Refresh usage now** button on the page) or `POST /tap` with `"event":"usage_refresh"` (double tap
  on the board) request a new reading: the server sends `POST` to the routine's webhook URL with the body
  `{"source":"sunny-face","reason":"manual"}` and the configured header (default `Authorization: Bearer <key>`).
  Responses: `202 started`, `429 rate_limited` (`retry_in` in s), `409 not_configured`.
  - Limit: after a successful call (HTTP 2xx), another one only after 10 min. If the call fails, you can try
    again in 30 s (to make it possible to debug the header). `usage.refreshing` stays `true` until a new `/usage`
    arrives, the call fails, or 5 min pass.
- `POST /usage/webhook` `{"url": "https://...", "key": "...", "header_name": "Authorization", "header_format": "Bearer {key}"}`
  saves to `/data/usage_webhook.json` (write-only; empty fields keep what is already saved; `{"clear": true}` deletes it).
  `header_format` must contain `{key}`. Examples: `X-Api-Key` + `{key}`; `Authorization` + `Bearer {key}`.
  On the page: **Grok Bot weekly usage** card → "Routine webhook" (only shows "configured ✓").

CLI on the box: `sunny-face --usage 8.2 2026-11-25T10:07:00-03:00`, `sunny-face --usage-get`, `sunny-face --usage-refresh`.

The external routine (once a day + when the webhook calls) reads the usage and calls `sunny-face --usage <pct> <resets_at>`.

## 9. Notifications (Teams / email / Grok Bot), since 0.6.0

**Board:** when `/state` includes `notify`, the screen switches (slides) to the notification: an icon per source (blue envelope
= email, bluish-purple "T" = Teams, purple eyes = Grok Bot, green bell = alert), the source name, a bold title
(up to 2 lines) and text (up to 3 lines), wrapped to fit the circle. The icon "jumps" on arrival, the text slides up, a halo
pulses, and the edge ring drains until the end of `ttl_s`. `high` priority: red ring and faster halo. A red dot
with a number = more alerts in the queue. **A tap (or swipe) closes it**; without a tap it disappears on its own at the end of the time. Both
send `POST /notify/ack`, and the next item in the queue appears. It shows on top of the face and the watch face; it does not appear during the portal,
OTA, or "Falta a URL". Previews: `preview/notificacoes.png`, `preview/notify_chegada.png`, `preview/notify_*.png`
(`firmware/tools/preview_notify.py`).

**Server** (all with `Authorization: Bearer <token>`):
- `POST /notify` `{"source":"teams|email|grokbot|generic","title":"...","text":"...","ttl_s":20,"priority":"low|normal|high","dedup_key":"..."}`
  → `{"ok":true,"id":N,"pending":n}`. Accepted aliases (`outlook`, `gmail` → email). Title up to 60, text up to 160
  characters. Queue of 10 (the oldest lowest-priority item is dropped); each alert waits for the board for up to 1 h. A repeated `dedup_key`
  returns the same id (`duplicate:true`).
- `GET /state` includes `notify` (the next one: highest priority, then oldest) or `null`. The board already polls
  every 3 s, so there is no extra request.
- `POST /notify/ack` `{"id":N,"reason":"tap|timeout|swipe"}` → responds with the next one right away.
- `GET /notify` (queue + last 30 acknowledged), `GET /notify/next`, `POST /notify/clear`.
- `POST /notify/token` generates a **restricted token** that can only call `POST /notify` (for n8n; the server stores only the
  hash in `/data/notify_token.json`). `{"clear":true}` deletes it.

CLI: `sunny-face --notify <source> "<title>" ["text"] [ttl_s] [priority]`, `--notify-get`, `--notify-clear`.
n8n: [`n8n/README.md`](n8n/README.md) and `n8n/sunny-notify-email-gmail.workflow.json`.

## 10. Weather forecast, since 0.7.0

**Gesture.** With the watch face on screen, a stationary **double tap** opens the forecast (since 0.8.1). The second tap starts within 400 ms of releasing the first and within 60 px of it; each tap follows the usual criterion (movement ≤ 28 px and < 800 ms, not a swipe and not the 4 s hold). A single tap does not open it. The board sends `GET /weather` when the double tap completes; it does not query in the 3 s poll.

Tapping the face is still the reaction (`POST /tap`), the second quick tap on the face still requests usage, tapping a notification still acknowledges it, and the horizontal swipe still switches face and watch. The vertical swipe, which since 0.8.0 opens the balls, only closes the forecast when it is open; it does not switch screens.

To go back: another tap (the second tap of a double tap, within 500 ms, is ignored so the screen does not flicker) or about 20 s. Swiping closes the forecast and **stays on the watch face**. A new notification, the portal, "Falta a URL", and OTA also close it.

**On screen.** A simple icon (sun, sun and clouds, cloud, fog, drizzle, rain, snow, lightning), a large temperature, a label in pt-BR, and, when the server sends them, the day's min/max. While fetching: "buscando o tempo..." ("fetching the weather..."). If the endpoint does not exist yet (old server), the network fails, or the API does not respond: "sem previsão agora" ("no forecast right now"). The edge ring drains until the end of the time on screen.

**Server.** `GET /weather` with the same `Authorization: Bearer <token>` as `/state`. It fetches right away (Open-Meteo by default, no key, in Cotia: latitude `-23.6036`, longitude `-46.9192`) and caches for about 10 min. Variables: `WEATHER_LAT`, `WEATHER_LON`, `WEATHER_PROVIDER` (`open-meteo` or `openweather`), `OPENWEATHER_API_KEY` (environment only, never in git), `WEATHER_PLACE`, `WEATHER_TIMEZONE`, `WEATHER_CACHE_S`. Details and the JSON format are in [`README.md`](README.md).

## 11. Tilt-controlled balls, since 0.8.0

Fourth screen. The QMI8658 (accelerometer on the same I2C bus as touch, GPIO6/GPIO7) was not initialized until 0.8.0. The gyroscope stays off. Since 0.8.2 the accelerometer also stays on in sleep mode, so the board wakes when it is moved (section 12). While the board is awake, the balls' gravity only matters while this screen is in front.

**How to get there.** On the face or the watch face, swipe your finger up or down. The screen slides vertically (~0.3 s). Swiping sideways still only switches face and watch. With the forecast or a notification open, the swipe only closes that layer, as before.

**How to go back.** Any swipe on the balls screen returns to the screen you came from. If the board rebooted on the balls screen, the swipe returns to the watch face. The choice is stored in the board's memory.

**On screen.** Seven colored balls roll inside the circle, bounce off the edge and off each other, and go around the time in the center (`HH:MM`, colon in the accent color; before NTP time, `--:--`). They follow the light/dark theme and the accent color. Since **0.8.1** gravity points toward the side that went down: in 0.8.0 the sensor's vertical axis was read as horizontal (held upright, the balls went to the right). Tilting is enough; no need to shake. Shaking still throws the balls outward. While the backlight is on, the sensor is read continuously with this screen in front; when the balls stop and the tilt does not change (~1°), the physics stops and the image is only redrawn when the minute (or the blinking colon) changes. A new tilt wakes it in the same frame. A stationary tap does nothing. Holding for 4 s opens the portal. The portal, "Falta a URL", and OTA still appear on the face; a new message and a remote reaction also bring the face and then give the balls back.

## 12. Sleep mode, since 0.8.2

After **1 minute** without a touch and without significant movement, the board sleeps instead of staying brightly lit. The brightness goes down in a smooth fade (~0.7 s) to a very low level, discreet in the dark but still readable, and the sleeping face appears: peacefully closed eyes, the head bobbing in a slow breath (~4 s), and a `zZz` rising slowly. The background is nearly black, so the room does not light up. The face is redrawn at about 10 frames per second; touch, the accelerometer, server polling, and OTA do not wait for that frame.

To change the delay, edit `BACKLIGHT_IDLE_MS` at the top of `firmware/src/main.cpp` (currently `60000`). The sleeping brightness is `BL_SLEEP` (currently `18`, on a scale where awake is `200`). If `BL_SLEEP` is `0`, the backlight turns off completely and drawing stops; the image stays frozen until someone wakes it.

The backlight uses the PWM the board already had (pin 2). The clock keeps working (NTP does not stop; when it wakes, the time is already correct), as do server polling every 3 s and OTA. On waking, the brightness fades back up to 200 and the previous screen reappears: face, watch, or balls. Sleep mode does not change the expression sent by the server. The `sleeping` / "dormindo" expression from `/state` is still the usual one (lowered eyes and `zZ` in the accent color, in the light or dark theme).

**What wakes it** (and, if the board was already awake, what restarts the minute):

- **A tap.** The finger that wakes it does nothing else: no reaction, no `/tap`, does not open the forecast, does not acknowledge a notification, and does not count as a swipe. Release and tap again for the action. The 4 s hold that opens the portal is on that next touch.
- **A new notification** arriving in `GET /state` (`notify`). It restarts the minute even when awake, to give time to read the alert.
- **Picking up or moving the board.** The QMI8658 accelerometer stays on (the gyroscope stays off). One reading every 120 ms. The pose in which the board is resting is the reference. About 14° away from that pose, in two consecutive readings, or a 0.5 g jolt in a single reading, counts as movement. With the board still on the table the variation is around 3° and it does not wake on its own. A slow pickup also counts: the degrees add up until they pass 14°. If the new pose has already passed that and you stay still for about 0.6 s, it becomes the reference; otherwise the board would never sleep in your hand. A smaller deviation, left still for about 8 s, also becomes the reference, so small nudges do not end up waking it on their own. A very slow slide, without tilting and without a jolt, may not count: the accelerometer does not see constant velocity.

Keeping the sensor on all the time uses tens of µA. The LED at low brightness uses much less than at 200. That is why 0.8.2 does not turn off the accelerometer when sleeping: the savings would be small, and the board would stop noticing that it was picked up. On the balls screen the gravity reading is still the usual one (every frame, while awake); sleep only reuses that sample, so it does not interfere with "shaking scatters". Shaking while asleep only wakes it and does not scatter the balls; the physics is paused. Without the chip on the board, touch and notifications still wake it; moving it does nothing.

The portal, "Falta a URL", and OTA do not enter sleep mode: they stay at normal brightness. Tap, swipe, double tap, forecast, balls, and notifications behave as in 0.8.1 while the board is awake.
