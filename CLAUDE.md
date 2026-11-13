# EKOS firmware

ESP32-S3 e-paper display firmware (C, ESP-IDF 6.0.1, FreeRTOS, LVGL). It exposes a local
HTTP REST API; the mobile app is optional but must stay in step with it.

Machine-specific details (serial port, device IP, IDF install path) go in `CLAUDE.local.md`,
which is git-ignored via `.git/info/exclude`.

## Layout

- `src/` — the ESP-IDF project (`src/CMakeLists.txt`); run every `idf.py` command from here.
  - `main/` — app entry, FreeRTOS tasks, state handlers (`state_handler/`), setup.
  - `components/` — `EPD`, `UI` (LVGL), `widgets`, `screen_manager`, `screen_scheduler`,
    `data_providers`, `filesystem_interface`, `wifi`, `ota`, `touch_gt911`, `HTTPS_request`,
    `HTTP_server`.
  - `components/HTTP_server/api/{system,ui}/` — REST handlers. Each prefix has a dispatcher
    (`*_dispatcher.c`) that routes by method and URI; handlers are declared in
    `include/API_system.h` / `include/API_ui.h`.
  - `littlefs/` — content of the LittleFS image (widget JSON templates).
  - `partitions.csv` — the 16 MB table: `nvs` (32K, wifi credentials and token), `nvs_keys` and
    `coredump` (reserved, unused), `otadata`, `phy_init`, two 6 MB OTA slots `ota_0` (0x40000) and
    `ota_1` (0x640000), then `littlefs` (3840K, up to the end of the flash). No factory app and no
    `fatfs`. See "Partition table, OTA rollback and LittleFS".
  - `sdkconfig` — tracked baseline config. Do not let a build rewrite it (see Build).
  - `sdkconfig.gt911` — overlay enabling `CONFIG_USE_GT911` (boards with the GT911 touch IC).
- `api/openapi.yaml` — the HTTP API contract (see "HTTP API contract").
- `ui_simulator/` — LVGL desktop simulator. `pcb/` — hardware files. `third_party/` — fonts.
- `docs_doxy/` is generated Doxygen output (see `Doxyfile`) and is not tracked.

## Build

Needs ESP-IDF **6.0.1** (`idf: ">=6.0.1"` in `src/main/idf_component.yml`; CI builds in the
`espressif/idf:v6.0.1` image). The CMake project is `ekos`, so the app image is `ekos.bin`. In a
non-interactive shell `idf.py` may only exist as an alias; `python $IDF_PATH/tools/idf.py` is
equivalent and is what was used to verify this file.

Run from `src/`. Each variant gets its own build dir and its own generated sdkconfig inside it
(`build/` is git-ignored); the tracked `src/sdkconfig` is only read, as a defaults file.

```bash
# standard (no GT911)
idf.py -B build/std -DSDKCONFIG=build/std/sdkconfig -DSDKCONFIG_DEFAULTS=sdkconfig build
```

```bash
# GT911 touch controller
idf.py -B build/gt911 -DSDKCONFIG=build/gt911/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig;sdkconfig.gt911" build
```

Verified on `dev` (`ee18ba0`) with IDF 6.0.1, no board involved: standard 36 s, GT911 35 s, both
first try in a fresh build dir; `src/sdkconfig` is byte-identical afterwards. `ekos.bin` is about
2.2 MB (0x2232e0 standard, 0x226a10 GT911) in a 6 MB slot (64% free). Each build prints 23
warnings (unused `TAG` variables, 5 deprecated `XML_GetCurrentLineNumber` calls in `caldav`, a few
unused variables and functions); a change should add none. CI builds the GT911 variant by appending
`CONFIG_USE_GT911=y` to the tracked `sdkconfig`; the `sdkconfig.gt911` overlay above does the same
without touching it.

On `fb1fc76` (IDF 5.3.5) a fresh build dir failed once on the generated
`widgets/Kconfig.projbuild`; that did not happen on `df97d4c`.

## Flash

```bash
idf.py -B build/gt911 -p /dev/ttyUSB0 flash
```

(about 45 s; adjust `-B` and `-p`). This writes the bootloader (0x0), the partition table (0x8000),
a blank otadata (0x12000) and the app at `ota_0` (0x40000); a blank otadata makes the bootloader boot
`ota_0`. It does not touch `nvs` or `littlefs`. The LittleFS image is built
(`littlefs_create_partition_image` in `main/CMakeLists.txt`) but is not part of `flash`. A board
that never received it has no widget templates (the boot log says `... the LittleFS image was not
flashed`; before the 2026-11 change `GET /api/ui/widgets/available` returned 500 and the log showed
`Failed to read template ...`). Flash it separately:

```bash
idf.py -B build/gt911 -p /dev/ttyUSB0 littlefs-flash
```

(about 20 s). This writes the whole 3840K `littlefs` partition (3 932 160 bytes) at `0xc40000`,
replacing anything stored there (templates, widget instances, `screens_schedule.json`); `nvs` is
untouched.

Never run `erase-flash`: NVS holds the wifi credentials and the API token. Ask before the first
flash of a board whose current firmware is unknown. `idf.py monitor` is interactive; use the
bounded serial reader below instead.

## Partition table, OTA rollback and LittleFS

The table (`src/partitions.csv`) and the bootloader options (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`
and `CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP`, both in `src/sdkconfig`) are written at the
first flash of a board and cannot be changed by OTA: a board that carries an older table has to be
reflashed over USB. A blank board needs `idf.py flash` (bootloader, table, otadata, app) and then
`littlefs-flash` (see Flash). Never write `0x9000-0x11000` (`nvs`). Not checked: how NVS reacts to the
leftovers of the old table (its otadata, phy_init and the start of its app lay in what is now the
NVS range) on a board that already carries a serial number.

Rollback (`components/ota/ota_validation.c`, the header explains the design). An image written by
OTA first boots as PENDING_VERIFY, and the bootloader goes back to the previous slot at the next
reset unless the app has marked it valid.

- `ota_validation_init()` is the first call of `app_main()`. `ota_validation_healthy()` is called at
  the end of `INIT_SETUP_UI` (NVS and LittleFS mounted, LVGL running, first frame sent; it does not
  wait for wifi or HTTP) and logs the time since boot: about 10 s, 13 s when LittleFS had to be
  formatted (one GT911 board, 2026-11-12).
- 20 s after that point the image is marked valid. If the point is not reached within 120 s the
  image is marked invalid and the board reboots into the previous slot (a stuck boot never resets
  by itself, so the bootloader alone would not roll back).
- Anything that resets the board or cuts its power on purpose must call
  `ota_validation_validate_now()` first. It is done before the power manager's light sleep and before
  `POST /api/system/config/reboot`; a future deep sleep or GPIO power cut has to do the same.
- The light sleep is manual (`esp_light_sleep_start()`, no tickless idle), so the FreeRTOS ticks do
  not advance while asleep (+0.19 s over a 47 s sleep): a window or timeout timed in ticks never
  elapses during a sleep.
- While an image is pending, `esp_ota_begin()` refuses a new update
  (`ESP_ERR_OTA_ROLLBACK_INVALID_STATE`; read in the IDF sources, not seen on a board), so
  `ota/start` should answer an error for about the first half minute after an update.

Seen on the board: an image that is never validated followed by a reset, a boot that hangs (guard at
120 s) and a crash after the healthy point each went back to the previous slot.

LittleFS (`components/filesystem_interface/lfs/`) is mounted at the start of `app_main()`, before
any task runs; `mount_lfs()` is idempotent and nothing unmounts it, so do not mount and unmount
around file accesses. esp_littlefs commits a file when it opens it, so `fopen("wb")` leaves an empty
file until the close. Write with `write_file_lfs()`, which writes `<file>.tmp` and `rename()`s it
under a mutex (leftover `.tmp` files are removed at mount). On a board, 14 of 18 resets with the old
write left an empty file; 80 resets (before the mutex was added) and 13 USB cuts with the new one
left no corrupted file.

## Serial log

Reads for N seconds after resetting the board (needs `pyserial`, which ESP-IDF's Python env has):

```bash
python - /dev/ttyUSB0 40 <<'EOF'
import sys, time, serial
s = serial.Serial(sys.argv[1], 115200, timeout=0.2)
s.setDTR(False); s.setRTS(True); time.sleep(0.1); s.setRTS(False)  # reset the board
end = time.time() + float(sys.argv[2])
while time.time() < end:
    sys.stdout.write(s.read(4096).decode("utf-8", "replace"))
EOF
```

Opening the port resets the board (CH340 DTR/RTS), so a read always shows a fresh boot. The boot
log prints the stored wifi password in clear (`wifi STA_mode: READ: SSID: ... PASS:...`): never
paste or commit raw logs.

Boot lines worth checking: `App version`, `OTA_VALIDATION: running image: ota_0, state VALID`,
`MOUNT LittleFS: mounted in N ms`, `MOUNT LittleFS: N widget template files in /littlefs/template`,
`GT911: TouchPad_ID` (GT911 build), `OTA_VALIDATION: healthy point reached N s after boot`,
`INIT_WIFI_CHECK: STA_CONNECTED`, `Got IP:`, `INIT_END: Need config`. With no stored wifi the board
stays in AP config mode (`STA_CONNECTED = NOT!`, `ESP_ERR_NVS_NOT_FOUND`). Error lines to look for:
`MOUNT LittleFS: Mount failed: FORMATTING the partition` (the partition was blank or damaged, everything
on it is lost) and `... the LittleFS image was not flashed` (no templates).

## HTTP smoke test

The HTTP server only runs in the *config* state. A board with stored wifi boots, updates its
widgets, then enters light sleep with wifi off about 35 s after boot (`POWER MANAGER: sleep
start`) and is unreachable until woken. Press one of the two switches to wake it (log:
`CONFIG_BEGIN_ISR`, then the HTTP server starts). The config session lasts `timeout_ms`
(3 600 000 ms, see `GET /api/system/config/timeout`; `POST .../timeout/extend` restarts it), and
`POST /api/system/config/complete` ends it at once. A board with no stored wifi stays in config
state in AP mode instead. Plan tests inside one session.

The device IP is in the `Got IP:` boot line and in the `ip` field of `device-info`. Read-only:

```bash
curl -sS -m 10 http://<device-ip>/api/system/config/ping
curl -sS -m 10 http://<device-ip>/api/system/config/device-info
curl -sS -m 10 http://<device-ip>/api/ui/screens
```

Expected: `{"status":"pong"}`, a JSON object with `firmware_version`, `ip`, `screen_count`, ...,
and `{"screens":[...]}`. Avoid POST/PUT/PATCH/DELETE on a real device unless that is the point
of the test (`reboot`, `ota/*`, `wifi/*` and `config/complete` have side effects).

OTA through the API (verified on a GT911 board, 2026-11-12, `ota_0` to `ota_1` and back with the
image it was already running): `POST /api/system/ota/start` `{"size":N,"session_id":"..."}` (erases
the inactive slot, `ota/info.next_partition`), then `POST /api/system/ota/upload` with 4096-byte
chunks (`Content-Type: application/octet-stream`, header `X-OTA-Offset: <offset>`; reply carries
`written` and `next_offset`), then `POST /api/system/ota/commit` (`{"status":"verifying"}`) and
`POST /api/system/ota/reboot`. A 2.25 MB image went up in 30 to 81 s over wifi, depending on the
run (23 s on the old 3 MB layout). The board then boots the other slot (`ota/info.active_partition`,
boot log `Loaded app from partition at offset 0x640000` when updating from `ota_0`), the new image
is validated by the rollback described below, and widgets stored on LittleFS survive. Errors come
back as HTTP 200 with `{"status":"error","error":...}`. `idf.py flash` writes the app to `ota_0`
and a blank otadata, so it puts the board back on `ota_0`.

## Commits

Conventional Commits, in English: `type(scope): imperative subject`, lowercase, about 100
characters at most.

- Types in use: `feat`, `fix`, `refactor`, `chore`, `build`, `docs`.
- Scope is the area or component: `http`, `widgets`, `wifi`, `epd`, `power_manager`,
  `update_manager`, `filesystem`, `ui`, `touch_gt911`, ...
- Issue references go at the end of the subject, `(#19)`, with `Closes #19` in the body when it
  finishes the issue. Bodies are wrapped near 72 columns and explain what and why; bullet lists
  are fine.
- Work happens on feature branches merged into `dev`; `main` carries releases tagged `vX.Y.Z`.

**Only the maintainer runs `git commit`.** When a change is ready, do not commit: prepare the
commit message and list the files that belong to it (`git status`, `git diff --stat`), leave them
uncommitted, and let the maintainer review and commit by hand. Merges are done only when the
maintainer asks for them. Never add a `Co-Authored-By` (or any other attribution) trailer to a
commit or merge message.

**Never push and never create a tag unless explicitly asked.** Per the maintainers, semver tags
trigger the GitLab release CI.

## HTTP API contract

The contract is the OpenAPI file `api/openapi.yaml` in this repo (OpenAPI 3.0.0, `info.version`
0.3.0 when it was added, copied unchanged from `static/openapi.yaml` in `ekos-docs`, branch
`dev`). The docs repo still serves its own copy to the public site: do not edit that repo from
here; moving the docs site over to this file comes later. Rules:

- Changes are additive only: new endpoints, new optional fields.
- Removing or renaming a field or endpoint, or changing a field's type, is breaking and needs a
  major version bump.
- Devices in the field run different firmware versions and the app must work with firmware N-1,
  so a new field may be absent from older devices.
- Update `api/openapi.yaml` first, then the handler, then the app.

State from the audit of 2026-11-06 against spec 0.3.0, run on a board flashed with `fb1fc76`
(checked on a device) and compared afterwards with the code of `origin/dev` (`df97d4c`) by reading
it, without a new board test. Error responses are plain text (`Content-Type: text/html`) rather
than the JSON `{"error": ...}` the spec describes. The Bearer auth endpoints and token check that
were missing at `fb1fc76` (404) are implemented since: `check_auth()` runs in every dispatcher and
the open routes match the spec; this is on `dev`/`main` after the v0.3.0 tag, not in v0.3.0.
`firmware_version` now comes from the application description (same value as
`ota/info.current_version`, since v0.3.0). Still true in the code of `df97d4c`:
`GET /api/system/wifi/status` is a stub; `GET /api/ui/widgets/available` returns template *file
names* (`foobar.json`) and `/api/ui/widgets/{name}` needs that exact name, both served as
`text/html`; `GET /api/ui/widgets/shown` returns the same list as `available`;
`PUT /api/ui/widgets` always reports `"success_count":0` even when widgets were drawn. Check the
code, not the spec, before relying on any of these.

## Known issues

Re-tested on 2026-11-06 (evening) directly on `dev` (`fbdab0d` = `df97d4c` + the `lvgl_lock` fix +
the spec merges), ESP-IDF 6.0.1, GT911 variant, both without and with a battery. Items below marked
"(re-confirmed)" were sent to the board again; others are still the `fb1fc76` measurements and are
expected to persist (byte-identical code) but were not re-run.

None of this was re-run after the merge of the 16 MB table, LittleFS and rollback work (`ee18ba0`,
2026-11-13). Reading the diff, the files these items name are untouched, except
`state_init_handler.c` (a log line and the rollback call) and the two widget GET handlers
(`available.c`, `{name}.c`), which now call `read_json_file(path)` without mounting and unmounting
LittleFS around it. Widgets are now restored from LittleFS (`/littlefs/instance`), not from FATFS.

- **`PUT /api/ui/widgets` bypasses authentication entirely.** `register_widgets()` registers it as
  a *separate* `httpd_uri_t` (`widgets_put_handler` in `widgets.c`) directly on the server, with no
  `check_auth()` call. The dispatcher that does carry the auth check
  (`widgets_dispatcher_handler`) only ever receives GET/DELETE on that prefix. Confirmed live: with
  auth enabled, `GET /api/ui/widgets/available` answers 401 without a token, `PUT /api/ui/widgets`
  answers 200. This lets an unauthenticated client draw, update or erase any widget while auth is
  on. Not in the `fb1fc76` audit, since auth did not exist yet there.
- Boot panic rate (re-confirmed): 0 panics in 100 boots without a battery, 0 in 100 with a battery
  connected, on `fbdab0d` with the lock fix. `battery` reads 0 with no battery and 78 with one
  connected (ADC_ATTEN_DB_2_5 + eFuse calibration, added after `fb1fc76`).
- JSON-nesting panics (re-confirmed, cause now identified): deeply nested bodies (tried 20-900
  levels) panic `PUT /api/ui/widgets`, `POST /api/ui/screens/active`, `POST /api/ui/screens/schedule`
  and `POST /api/system/ota/start` **non-deterministically** (not at every depth, not every time).
  Cause: cJSON's `cJSON_Parse`/`cJSON_Delete` recurse once per nesting level with no depth limit,
  inside the httpd task's own stack; deep enough input overflows that stack, which only becomes
  visible later (at the next FreeRTOS context switch, inside `vTaskSwitchContext` /
  `vPortYieldFromInt`), so the backtrace rarely points at application code. The exact depth that
  overflows depends on how much stack the call path leading to `cJSON_Parse` already used, which is
  why the same depth on `wifi/switch`, `wifi/credentials` or `PATCH device-info` (900 levels, same
  session) never panicked: their call path is shallower. `POST /config/auth` cannot panic this way,
  since it reads into a fixed 64-byte buffer before parsing.
- `wifi/credentials` and `wifi/switch` non-string panics (re-confirmed, same lines:
  `nvs_wifi.c:22`, `wifi_switch.c:31`).
- Erase-undrawn-widget panic (re-confirmed, cause now identified): `unregister_widget()` in
  `main/widget_manager_task.c:105` calls `current->widget->erase_function()` unconditionally.
  `lvgl_clear_screen()` in `components/UI/lvgl_utils/screen_manager.c` does the equivalent call only
  `if (head->widget->lv_obj != NULL)` — the guard `unregister_widget` is missing. A widget restored
  from storage at boot (FATFS then, LittleFS now) but never drawn (`lv_obj == NULL`) reproduces it
  reliably as long as it stays undrawn; once a widget happens to get drawn (e.g. by being on the
  active screen at boot), erasing it is fine, which is why this does not reproduce every time.
- Authentication defaults to `disabled` on every NVS tried (empty, and the original one restored
  after a wipe): `nvs_auth_config_load()` creates the `auth` namespace with `AUTH_MODE_DISABLED` and
  a fresh random token the first time it is read. With auth disabled (the default), every documented
  route answers normally with no `Authorization` header at all — this is what the mobile app sends.
  With auth enabled, the open routes match the spec (`ping`, `device-info` GET, `wifi/scan`,
  `wifi/connect`, `wifi/credentials` POST) plus the `PUT /api/ui/widgets` bypass above;
  `PATCH /config/device-info` is also open in practice because the open-route check matches by URI
  only, not by method.

The following, unless marked "re-confirmed" above, were measured on `fb1fc76` only. The code
involved is byte-identical in `df97d4c`/`fbdab0d`, so they are expected to persist, but were not
re-sent to the board on 2026-11-06 evening. The `nvs_wifi.c` change upstream only closes the NVS
handle on error paths; it does not add a `cJSON_IsString` check.

- Intermittent boot panic on `dev` (`fb1fc76`): 2 of 100 resets of a GT911 board (no battery
  reading) panicked in the LVGL task about 10.6 s after boot (`LoadProhibited`, in
  `lv_obj_refr_size` or in `lv_tlsf_free` from `lv_draw_image`); an earlier session also saw the
  automatic reboot loop until the task watchdog fired. Cause: `state_init_handler` calls
  `draw_splash_screen()` without `lvgl_lock()` while the LVGL task runs. Fixed on `dev` by `784c639`
  (merge `e39a709`): 0 panics in 100 boots, and temporary stress
  code in the splash function panicked 20/20 boots without the lock and 0/20 with it. A reset
  recovers a panicked boot. To measure the rate, reset the board N times with a script (opening
  the port resets it) and read about 16 s each; flash saved images with `esptool`, not
  `idf.py flash`, which rebuilds first.
- `POST /api/system/wifi/credentials` with a non-string `ssid`/`password` (`{"ssid":1,"password":2}`)
  panics the board (`LoadProhibited`, `nvs_set_str(NULL)` from `nvs_wifi_write_credential`); it
  reboots by itself 5 s later with the NVS intact. `wifi/switch` has the same unchecked
  `valuestring` use. Both handlers also never free the request body.
- `PUT /api/system/wifi/connect` while already on the stored network sends `200` and then a second
  `500` response on the same connection. `POST /api/system/wifi/switch` to an unreachable network
  takes about 20 s (HTTP down), then falls back to the stored network; the NVS is only rewritten
  on success.
- Hostile-input tests on `fb1fc76` (board in config mode, then in AP mode with an empty NVS), each
  confirmed by a request that was sent to the board:
  - Reboots (panic, the board restarts by itself): `POST /wifi/switch` with non-string
    `ssid`/`password` (`wifi_switch.c:31`); `PUT /ui/widgets` with a body nested about 900 levels
    deep (the JSON parse runs in the small HTTP task stack); `PUT /ui/widgets` erasing a widget
    that was restored at boot (from FATFS at that time) but never drawn, such as one on a
    non-active screen (`lv_obj_delete(NULL)` in `widget_simple_date_erase`).
  - No crash: `action` outside 0..2, extreme widget positions and sizes (including `INT_MAX`),
    wrong types in widget fields, 50 widgets in one request, 30 idle connections, malformed
    headers, an 8 MB body. `PATCH device-info` with a numeric `device_name` answers 200.
  - `wifi/credentials` and `wifi/switch` never free the request body: 20 requests of 20 KB leak
    about 400 KB of PSRAM each, and a few multi-MB bodies take PSRAM from 8.2 MB to 2.1 MB until
    the next reboot.
  - A client that sends `Content-Length: 100` and then stalls blocks the whole HTTP server until
    it closes the socket (`read_http_request_content` loops forever on timeouts).
  - `GET /api/ui/widgets/../screens_schedule.json` serves a file outside the template directory;
    percent-encoded `..` does not work.
  - `POST /ui/screens/active {"screen_id":257}` is accepted and switches to screen 1 (cast to
    `uint8_t` before the range check); `1.5` is accepted as 1.
  - `POST /wifi/credentials` accepts a 40-character SSID (no length check).
  - `ota/start` with a string `size` is accepted; once a session is started there is no abort,
    so `ota/start` answers `ESP_ERR_INVALID_STATE` (as HTTP 200) until the next reboot.
  - Query strings: `GET /api/system/config/ping?x=1` answers 404, `GET /api/ui/screens?x=1` 501.
- With an empty NVS the board starts in AP mode (`EKOS-Connect`, `192.168.4.1`), `device-info`
  gets defaults derived from the MAC (`device_name` `EKOS-<MAC>`, `serial` `S3-<MAC>`), and
  `PUT /wifi/connect` still answers 200 `connecting`.
- The boot log prints the stored wifi password in clear (`components/wifi/STA_mode.c`).
- `W EPD: epd_wait_flush_complete: TIMEOUT` was seen once, about 6 s after `config/complete`
  following the erase of the last widget on the active screen (not seen in other captures).
