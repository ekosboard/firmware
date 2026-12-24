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
  - `littlefs/` — content of the LittleFS image: `template/<widget_type>.json` (the widget
    templates, schema 1; they are also embedded in the app image, see "Widget templates and
    instances") and an empty `instance/` directory.
  - `partitions.csv` — the 16 MB table: `nvs` (32K, wifi credentials and token), `nvs_keys` and
    `coredump` (reserved, unused), `otadata`, `phy_init`, two 6 MB OTA slots `ota_0` (0x40000) and
    `ota_1` (0x640000), then `littlefs` (3840K, up to the end of the flash). No factory app and no
    `fatfs`. See "Partition table, OTA rollback and LittleFS".
  - `sdkconfig` — tracked baseline config. Do not let a build rewrite it (see Build).
  - `sdkconfig.gt911` — overlay enabling `CONFIG_USE_GT911` (boards with the GT911 touch IC).
- `api/openapi.yaml` — the HTTP API contract (see "HTTP API contract"). `api/schema/` — the JSON
  Schemas of the widget template and of the widget instance, referenced by `openapi.yaml`.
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

A build dir keeps its own generated `sdkconfig`, and that file wins over the defaults files:
reusing a dir for another variant keeps its old `CONFIG_USE_GT911` (seen on 2026-11-29: reconfiguring
a dir that had been built as GT911 with a "standard" command left it GT911). Use a new `-B` dir
for each variant.

The standard command reads `src/sdkconfig` as it is. If the working copy carries
`CONFIG_USE_GT911=y` (check with `grep USE_GT911 src/sdkconfig`; it did on 2026-11-29, uncommitted),
that build is a GT911 build: both `ekos.bin` came out at 2 338 080 bytes. For a real standard build
add an overlay file holding the single line `# CONFIG_USE_GT911 is not set`, kept outside the repo:

```bash
# standard, when src/sdkconfig has CONFIG_USE_GT911=y (the overlay is that one line, any absolute path)
idf.py -B build/std-new -DSDKCONFIG=build/std-new/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig;/abs/path/no-gt911.defaults" build
```

Verified on `dev` (`ee18ba0`) with IDF 6.0.1, no board involved: standard 36 s, GT911 35 s, both
first try in a fresh build dir; `src/sdkconfig` is byte-identical afterwards. `ekos.bin` is about
2.2 MB (0x2232e0 standard, 0x226a10 GT911) in a 6 MB slot (64% free). Each build then printed 23
warnings (unused `TAG` variables, 5 deprecated `XML_GetCurrentLineNumber` calls in `caldav`, a few
unused variables and functions). `caldav` no longer uses expat: since 2026-12-08 each build prints 18;
a change should add none. CI builds the GT911 variant by appending `CONFIG_USE_GT911=y` to the tracked
`sdkconfig`; the `sdkconfig.gt911` overlay above does the same without touching it.

On `fb1fc76` (IDF 5.3.5) a fresh build dir failed once on the generated
`widgets/Kconfig.projbuild`; that did not happen on `df97d4c`.

Seen on 2026-11-29 with IDF 6.0.1: the old `src/build/std` and `src/build/gt911` dirs, made with IDF
5.3.5, cannot be reused: CMake stops with `The source ".../v6.0.1/..." does not match the source
".../v5.3.5/..." used to generate cache`. Use a new `-B` dir (that day: `build/lot1-gt911` and
`build/lot1-nogt911`). The same day, on `feat/template-lot1` (uncommitted; `src/sdkconfig` with
`CONFIG_WIDGET_FOOBAR` and `CONFIG_WIDGET_SEEDBOX_MONITORING` off): clean standard build 34 s;
`ekos.bin` 2 344 352 bytes (0x23c5a0) GT911 and 2 330 160 bytes (0x238e30) standard, i.e. 62.7% and
63.0% of the 6 MB slot free; 22 distinct warnings in the clean builds, none in the files of the
change, and `src/sdkconfig` was not rewritten by the builds.

## Flash

```bash
idf.py -B build/gt911 -p /dev/ttyUSB0 flash
```

(about 45 s; adjust `-B` and `-p`). This writes the bootloader (0x0), the partition table (0x8000),
a blank otadata (0x12000) and the app at `ota_0` (0x40000); a blank otadata makes the bootloader boot
`ota_0`. It does not touch `nvs` or `littlefs`. The widget templates travel inside the app image:
`widget_templates_sync()` (see "Widget templates and instances") checks them at every start and writes
the ones that changed, so the LittleFS image is no longer needed for the templates: an app written
with esptool (below) did it on 2026-11-29, and so did an OTA update on 2026-11-30 (image with one
template description changed: `5 up to date, 1 written` after the OTA, no `littlefs-flash`);
`idf.py flash` should too, not tried. The image is still built (`littlefs_create_partition_image` in `main/CMakeLists.txt`)
but is not part of `flash`. A board whose LittleFS was never flashed (blank partition) has not been
tried with this firmware; the code logs a warning, `... the firmware writes its widget templates at
start`, and creates `template/` and `instance/` (read in `lfs_init.c` and `widget_template_sync.c`).

To write only the app and keep everything stored on the board (instances, screen lists, wifi), use
esptool from the build dir (done three times on 2026-11-29, about 33 s each; `--after no-reset` when a
serial capture opens the port next, because opening it resets the board, see "Serial log"):

```bash
python -m esptool --chip esp32s3 -p /dev/ttyUSB0 -b 460800 --before default-reset --after no-reset \
    write-flash --flash-mode dio --flash-freq 80m --flash-size detect 0x40000 ekos.bin
```

Caution: that writes `ota_0`. A board whose otadata selects `ota_1` (the test board did on 2026-12-10, after OTA
updates) keeps running its OLD image from `ota_1` although the write and its hash are fine. Read
`Loaded app from partition at offset` and `Compile time` in the boot log after the flash; write to `0x640000`
when the board runs `ota_1`. (`idf.py flash` writes a blank otadata, which boots `ota_0`.)

The LittleFS image can still be written separately:

```bash
idf.py -B build/gt911 -p /dev/ttyUSB0 littlefs-flash
```

(about 20 s). This writes the whole 3840K `littlefs` partition (3 932 160 bytes) at `0xc40000`,
replacing anything stored there (templates, widget instances, screen lists, `screens_schedule.json`);
`nvs` is untouched.

Never run `erase-flash`: NVS holds the wifi credentials and the API token. Ask before the first
flash of a board whose current firmware is unknown. `idf.py monitor` is interactive; use the
bounded serial reader below instead.

## Release (tag `vX.Y.Z`)

The release is made by `.gitlab-ci.yml` when a tag `vX.Y.Z` (or `vX.Y.Z-suffix`, published as a pre-release) is pushed;
there is no pipeline on branches. Nothing is pushed or tagged without the maintainer asking.

1. **Version.** `project(ekos VERSION x.y.z)` in `src/CMakeLists.txt` is the version the binary announces
   (`firmware_version` of `GET /api/system/config/device-info`, `current_version` of `GET /api/system/ota/info`);
   the app compares it with the tag of the GitHub release. The job `check:version` fails when the tag differs
   from it. Change it in the commit that is tagged (the API version, `api_version`, is separate: it comes from
   `api/openapi.yaml`).
2. **Widgets.** The widgets that are built are read from `src/sdkconfig` (`components/widgets/CMakeLists.txt` reads
   `CONFIG_WIDGET_<NAME>=y` in that file, not in the build directory), so the committed `src/sdkconfig` must hold the
   set to ship, with `CONFIG_USE_GT911` unset (the GT911 variant adds it with `src/sdkconfig.gt911`).
3. **Build.** Two jobs, out of tree like above: `build/std` (`sdkconfig`) and `build/gt911` (`sdkconfig;sdkconfig.gt911`).
   Check both build locally before tagging; the image is `espressif/idf:v6.0.1`, the version `src/main/idf_component.yml`
   asks for.
4. **Files** (GitHub release `ekosboard/firmware`, linked from the GitLab release; names read by the app,
   `lib/ota/release.ts`): `ekos_ota_vX.Y.Z[_gt911].bin` (update), `ekos_merge_vX.Y.Z[_gt911].bin` (whole 16 MB flash) and
   a `.sha256` for each. `ci/merge-image.sh` builds the merged image and reads the offsets from the partition table
   of the build: nothing is written by hand.
   **The merged image overwrites everything from 0x0 to the end of `littlefs`, `nvs` included** (Wi-Fi, API token,
   serial number): it is for a blank board. To update a board, flash or send the `ekos_ota` file.
5. **Notes.** `CHANGELOG.md` is the text of the release and what the app shows as "What's new" (first 900 characters).
   Lines go to `[Unreleased]` while working; before tagging, rename it `[X.Y.Z] - date`. `ci/release-notes.sh X.Y.Z`
   prints a section; `check:version` fails when the section of the tag is missing or empty. Short, English, for users.
   Releases are meant to come every week: the notes are written at the same time as the change, not at the tag.
6. **Docs.** `deploy:doxygen` generates the code reference and sends it to `/var/www/ekos_doxy/` (docs.ekosboard.com/code/).
   The docs site (`ekos_docs`) has its own pipeline.

Run `ci/merge-image.sh build/std /tmp/test.bin` (ESP-IDF environment active) to check the merged image of a build.

## Partition table, OTA rollback and LittleFS

The table (`src/partitions.csv`) and the bootloader options (`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`
and `CONFIG_BOOTLOADER_SKIP_VALIDATE_IN_DEEP_SLEEP`, both in `src/sdkconfig`) are written at the
first flash of a board and cannot be changed by OTA: a board that carries an older table has to be
reflashed over USB. A blank board needs `idf.py flash` (bootloader, table, otadata, app); the
LittleFS image is optional for the widget templates (see Flash, a blank LittleFS was not tried with
the embedded templates). Never write `0x9000-0x11000` (`nvs`). Not checked: how NVS reacts to the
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
- While an image is pending, `esp_ota_begin()` refuses a new update: `ota/start` answers
  `ESP_ERR_OTA_ROLLBACK_INVALID_STATE` ("Running app has not confirmed state"; seen on 2026-11-30).
  The image stays `PENDING_VERIFY` for about 30 s after an OTA reboot: the healthy point at about
  10 s, then `image marked valid` 20 s later (seen 2026-11-30).

Seen on the board: an image that is never validated followed by a reset, a boot that hangs (guard at
120 s) and a crash after the healthy point each went back to the previous slot. Seen again on
2026-11-30 with an image that calls `abort()` early in `app_main` (about 212 KB, installed by OTA): the
boot log shows `OTA_VALIDATION: running image: ota_0, state PENDING_VERIFY`, `abort() was called`,
reset `RTC_SW_CPU_RST`, then the bootloader loads the previous image from the other slot (about 6 s)
and the log says `state VALID`. After a rollback the board boots normally and goes to sleep as usual
(no config window, see "HTTP smoke test"), so the app only sees the rollback after a button press.
Not done: detecting a rollback without a press (idea: a second criterion,
`esp_ota_get_last_invalid_partition()`, plus a one-shot NVS marker, otherwise the window would reopen
at every boot for days).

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

Opening the port reset the board on 2026-11-29 (CH340 DTR/RTS), so a read showed a fresh boot. On
2026-11-30 (reading with the `pyserial` of the IDF environment, zsh alias `get_idf_v6-0-1`, so
`zsh -ic`) opening the port did NOT reset it: the uptime kept counting (18 374 s). Both are
observations; the cause of the difference was not looked into. Do not count on either: to be sure
of a fresh boot, reset explicitly as in the script above. Images older than
`fix/api-auth-methods` print the stored wifi password in clear in the boot log (`wifi STA_mode: READ:
SSID: ... PASS:...`), the content of every file `write_file_lfs()` writes (widget instances with their API
keys) and each key and value of a `PUT /api/ui/widgets`: never paste or commit raw logs of such an image.

Boot lines worth checking: `App version`, `OTA_VALIDATION: running image: ota_0, state VALID`,
`MOUNT LittleFS: mounted in N ms`, `MOUNT LittleFS: N widget template files in /littlefs/template`
(counted before the sync below, so it still shows the files that were there: 8 on 2026-11-29 on a
board that had the old image),
`widget_templates_sync: N templates up to date, N written, N removed, N failed` (a normal start says
`6 up to date, 0 written, 0 removed, 0 failed` with `foobar` and `seedbox_monitoring` off in
`src/sdkconfig`; `template/<file> written`
after an app update that changes a template, `removed template/<file>` for files that are not
templates of this firmware), one
`widget_template: <name>: loaded (N settings, wifi required|not needed, user values applied from the
instance | no instance yet, template defaults)` per compiled widget,
`GT911: TouchPad_ID` (GT911 build), `OTA_VALIDATION: healthy point reached N s after boot`,
`INIT_WIFI_CHECK: STA_CONNECTED`, `Got IP:`, `INIT_END: Need config`. After an OTA reboot (seen
2026-11-30): `OTA_VALIDATION: running image: ota_0, state PENDING_VERIFY`, `INIT_END: Need config = no,
but this image was just installed by OTA: config window of 5 min`, `CONFIG_BEGIN_POST_UPDATE: config
window of 5 min after an OTA update`, then `image marked valid (stable), rollback cancelled`; at the
end of the window `CONFIG_TIMEOUT: Timeout atteint, retour à l'état IDLE`, `CONFIG_EXIT: ENTER`,
`Stop webserver` (see "HTTP smoke test"). With no stored wifi the board
stays in AP config mode (`STA_CONNECTED = NOT!`, `ESP_ERR_NVS_NOT_FOUND`). Error lines to look for:
`MOUNT LittleFS: Mount failed: FORMATTING the partition` (the partition was blank or damaged, everything
on it is lost). From the code, not seen on a board: `widget_template: <name>: ...` errors followed by
`WIDGET: <name>: not registered, its template was refused` (the widget is then unknown to the API),
and `widget_templates_sync: ... FAILED`. The old `... the LittleFS image was not flashed` error no
longer exists: a missing or empty `template/` is a warning, `... the firmware writes its widget
templates at start`. `I2C_MANAGER write failed` and `PROVIDER_BME680: bme68x_init failed` errors
appeared at every boot of the desk GT911 board on 2026-11-29 (not investigated).

## HTTP smoke test

The HTTP server only runs in the *config* state. A board with stored wifi boots, updates its
widgets, then enters light sleep with wifi off about 35 s after boot (`POWER MANAGER: sleep
start`) and is unreachable until woken. Press one of the two switches to wake it (log:
`CONFIG_BEGIN_ISR`, then the HTTP server starts). The config session lasts `timeout_ms`
(3 600 000 ms, see `GET /api/system/config/timeout`; `POST .../timeout/extend` restarts it), and
`POST /api/system/config/complete` ends it at once. A board with no stored wifi stays in config
state in AP mode instead. Exception since slice 2: when the station has not connected after the
wait (up to 20 s, ended at once by a definitive failure), the board opens its setup access point
and the session lasts 5 minutes, not an hour (see "Setup access point"). Plan tests inside one session.

One press keeps the HTTP server up for about an hour, not 35 s: on 2026-11-29 `timeout_ms` was
3 600 000 and `remaining_ms` 3 549 236 shortly after a press; the 35 s is only the delay before light
sleep when nobody presses. After any restart (`POST /api/system/config/reboot`, a flash) the board
goes back to sleep and needs a new press (seen on 2026-11-29). Opening the serial port reset it on
2026-11-29 but not on 2026-11-30 (see "Serial log").

Exception, the 5 minute window after an OTA (commit `5308f64`). After the reboot of an OTA update the
board answers HTTP again about 18 s later, without any press, and stays reachable 5 minutes
(`GET /api/system/config/timeout`: `timeout_ms` 300000; seen 2026-11-30). Log lines are in "Serial
log". `POST /api/system/config/timeout/extend` gives 5 more minutes
(`{"status":"extended","timeout_ms":300000}`, seen). At the end of the window (seen): `CONFIG_TIMEOUT`,
`CONFIG_EXIT`, `Stop webserver`, the screen is redrawn and the widgets are updated, then the power
manager cuts wifi and the board sleeps; no more HTTP answers, and the `sleep start` line is not
printed on the serial port in that case. During the window the update scheduler does not run, so the
widget data are only updated at the end of it (seen). The window does NOT open after a normal reset
(image `VALID`) nor after a rollback: the board boots as usual, the power manager puts it to sleep
about 46 s later and there is no HTTP without a press (seen). Read in the code, not tried:
`ota_validation_booted_pending()` (`ota_validation.c`); the event `CONFIG_BEGIN_POST_UPDATE`
(`state_manager.h`) and `POST_UPDATE_WINDOW_MS` (`main.h`); `state_init_handler.c` posts the event at
`INIT_END` instead of `CONFIG_EXIT` when `need_config` is false and the image was pending;
`state_config_handler.c` starts the `http_server` task, arms the existing timer at 5 minutes, draws
the widgets (`draw_active_screen()`, factored out of `CONFIG_EXIT`) and does not post what
`CONFIG_EXIT` posts next, so the board does not sleep during the window.

The device IP is in the `Got IP:` boot line and in the `ip` field of `device-info`. Read-only:

```bash
curl -sS -m 10 http://<device-ip>/api/system/config/ping
curl -sS -m 10 http://<device-ip>/api/system/config/device-info
curl -sS -m 10 http://<device-ip>/api/ui/screens
curl -sS -m 10 http://<device-ip>/api/ui/widgets/available
curl -sS -m 10 "http://<device-ip>/api/ui/screens/layout?screen=0"
```

Expected: `{"status":"pong"}`, a JSON object with `firmware_version`, `ip`, `screen_count`, ...,
`{"screens":[{"screen_id":0,"active":true,"widgets":[...]}, ...]}`, the file names of the templates of
the compiled widgets (`["apple_calendar.json", ...]`) and the widgets placed on the screen. To compare
a served template (`GET /api/ui/widgets/<name>.json`) with `src/littlefs/template/<name>.json`, compare
the parsed JSON: `{name}.c` prints the parsed file again with `cJSON_Print` (read in the code; the
checks of 2026-11-29 compared parsed JSON). Avoid POST/PUT/PATCH/DELETE on a real device unless that
is the point of the test (`reboot`, `ota/*`, `wifi/*` and `config/complete` have side effects).

OTA through the API (verified on a GT911 board, 2026-11-12, `ota_0` to `ota_1` and back with the
image it was already running; replayed on 2026-11-30 with about ten installs of 2.3 MB images):

- `GET /api/system/ota/info`: `{"device_id":"esp32-s3","current_version":"0.3.0","active_partition":"ota_1",
  "next_partition":"ota_0","max_payload":4096}` (seen). `current_version` is the version of the
  APPLICATION: two different images with the same version report the same value, only
  `active_partition` proves the image changed. There is no slot size in it (idea, additive, not done).
- `GET /api/system/ota/status`: `{"state":"idle"|"writing","offset":N,"total":N,"progress":P}` (seen).
- `POST /api/system/ota/start` `{"size":N,"session_id":"app-..."}` erases the inactive slot
  (`ota/info.next_partition`; 3 to 7 s, seen). Read in the code: it reads only `size` and
  `session_id`; there is no SHA field on the board side (fw#4 not done on the board) and `size` is
  never compared with the slot size.
- `POST /api/system/ota/upload`, `Content-Type: application/octet-stream`, header
  `X-OTA-Offset: <offset>`, chunks of 4096 bytes; the reply carries `written` and `next_offset`.
  Seen on 2026-11-30: 2.34 MB in 29 to 39 s (about 80 KB/s), free internal heap steady at about
  84 KB (largest block 31.7 KB), no reset and no watchdog in about ten installs (fw#3 not reproduced).
  On 2026-11-12 a 2.25 MB image took 30 to 81 s depending on the run (23 s on the old 3 MB layout).
- `POST /api/system/ota/commit` answers `{"status":"verifying"}` or an error, then
  `POST /api/system/ota/reboot` answers `{"status":"rebooting"}`. Errors of all these routes come back
  as HTTP 200 with `{"status":"error","error":"ESP_ERR_..."}`. `POST /api/system/ota/abort` (API 0.7.0,
  `feat/ota-failure`, seen on the GT911 board on 2026-12-04) cancels the open session: `{"status":"aborted"}`, also when none is open.
- The board then boots the other slot (`ota/info.active_partition`, boot log `Loaded app from
  partition at offset 0x640000` when updating from `ota_0`), the new image is validated by the
  rollback described above, and widgets stored on LittleFS survive. `idf.py flash` writes the app to
  `ota_0` and a blank otadata, so it puts the board back on `ota_0`.

What the board checks (seen 2026-11-30): a corrupted image (one byte changed in the middle) is
refused at the COMMIT by `esp_ota_end` (`Checksum failed. Calculated 0x49 read 0xb6`,
`ESP_ERR_OTA_VALIDATE_FAILED`) and the boot partition does not change. An image larger than the slot
(6 295 552 bytes) is refused DURING the write, at offset 6 291 456 (the slot size, 0x600000), with
`ESP_ERR_INVALID_SIZE` for every following chunk; the failure comes after about 85 s. What does not
exist: any check of a SHA sent by the app, any comparison of `size` with the slot, and any refusal
under a battery threshold (fw#31, not done).

OTA session context (commit `5f64c67`, then `feat/ota-failure`: `ota_context.c`, and `ota_session.c` for the
bookkeeping, host test `components/ota/tests/host/run.sh`). Seen on 2026-11-30, before `feat/ota-failure`: after a
failed commit `ota/status` goes back to `idle` and a new `start` is accepted without restarting the board. Since
`feat/ota-failure` (seen on the GT911 board on 2026-12-04, auth disabled, 2 x 29 checks): every failure closes the session (a write refused, a
commit refused, `abort`, or 60 s without a byte: the context gives the session up by itself, whoever looks first)
and records its cause, `ota/status` then answers `state` `idle` and `error` `WRITE_ERROR`, `COMMIT_REFUSED`,
`TIMEOUT` or `ABORTED` until the next accepted `start`; a live session (data less than 60 s ago) still refuses a
`start`, with any `session_id`. A failure erases the first sector of the partial image and never touches otadata,
so the running image stays the boot image (seen: after the failures `active_partition` unchanged, a restart boots the same slot `VALID`, the first bytes of the partial slot read `ff`). `esp_ota_end` always frees the handle (read in IDF 6.0.1).

How the OTA was tested end to end (2026-11-30, GT911 board, IDF 6.0.1), to repeat:

- Test images, each from a NEW build dir (GT911): T0 = `dev` as is; T1 = T0 with one template
  description changed TEMPORARILY (source restored afterwards, sha256 checked); T2 = T1 with one byte
  changed; T3 = T1 padded with zeros beyond the slot size; T4 = an `abort()` temporarily added early in
  `app_main` (about 212 KB). Restore the sources and check that `git status` shows nothing of it.
- Install from the mobile app ("Firmware from an address", served with
  `python3 -m http.server 8000 --bind <IP of the machine>`), or replay the protocol above with a small
  script (`urllib`: start, 4096-byte chunks, commit, reboot, then a ping every second on
  `/api/system/config/ping`). The window of 5 minutes after the reboot is the time to run the checks.
- Serial capture: see "Serial log" (and its caveat on the reset).

## Board recovery (Wi-Fi not reachable at boot), slice 1

On `feat/board-recovery`, API 0.7.0, tested on the GT911 board on 2026-11-30 (GT911 image only; the
standard variant did not run on a board in slice 1; it did in slice 2, see below). Marked *seen* (observed on the board) or *read*.

- Boot with a saved network that cannot be joined (`INIT_WIFI_CHECK`, `WIFI_STA_FAIL_BIT`, 23 to 29 s after
  boot): nothing is erased, `network_status` and the credentials are untouched, no access point is
  opened. The board draws the "No Wi-Fi" screen (`draw_screen_wifi_failed()`, saved SSID and one line of
  reason), keeps it `WIFI_FAILED_SCREEN_HOLD_MS` (30 s, or until a switch press loads another screen), then
  posts `INIT_END`: the normal cycle runs and the board sleeps (*seen*). Log: `INIT_WIFI_CHECK: STA FAIL:
  <reason> (code N), the saved network is kept`.
- Without a valid time (`widget_schedule_time_is_synced()` false: the Wi-Fi was not joined since the power
  came) the screen scheduler no longer stops the cycle: it notifies the update manager, which asks for a Wi-Fi
  attempt at its next wake, after 5, then 10, 20, 40, 60 minutes (`TIME_RETRY_*` in `main.h`; 300 000,
  600 000, 1 200 000 ms *seen*). When the Wi-Fi comes back, SNTP runs, the cycle waits for it, then the
  board wakes again 1 s later to redo the delays and the screen schedule with the real time (*seen* with
  a phone hotspot switched on after the failure). A press on a switch wakes the board and the exit of the
  config state puts it back to sleep (*seen*; it was a dead end before).
- The state of the station is `wifi_link.c` (`GET /api/system/wifi/status`): `idle|connecting|connected|failed`,
  `reason` and the raw `reason_code`. Codes *seen*: wrong password on the WPA3 home network 202 and 205
  alternate; on a phone hotspot 202/205 or 2/205; absent network 201. `wrong_password` is any
  authentication-class code during the attempt (205 alone is not one). A watchdog of 40 s ends an attempt
  that never ends (`timeout`, or `no_ip`): *read*, not seen.
- `PUT /api/system/wifi/connect` returns at once (`connecting`) and the HTTP task stays free (*seen*, in
  AP mode; the radio stalls the AP for about 2 s at each scan). A success is written to `network_status` when
  the attempt ends; a failure is not any more (slice 2): it used to make the next boot open the access point,
  which the "opens on a gesture only" decision forbids (*seen*, see "Setup access point").
  `status` is only reachable when the board has an address: in AP mode, or on a network.
- Opening the serial port reset the board again on 2026-11-30 (20:35); reset explicitly and wait.

## Setup access point (slice 2)

On `feat/board-recovery`, API 0.7.0 (no contract change). Tested on 2026-12-01 on a NEW board, **standard variant** (MAC
`44:b1:76:c6:0b:b0`, blank flash). The GT911 variant compiles (same 22 warnings) but did not run on a board in this slice.
*seen* = observed on the board or a phone, *read* = only in the code.

- **Identity** (`wifi/ap_identity.c`, pure part `ap_password.c`). SSID `EKOS-Connect-XXXX`, XXXX = last 4 hex digits of the
  station base MAC, uppercase (`EKOS-Connect-0BB0`, *seen*). Password: 10 characters from 31 symbols (`a-z` without `o l i`,
  plus `2-9`), rejection sampling, WPA2-PSK, channel 1, 4 clients. Kept in NVS, namespace `ap_setup`, key `password` (its own
  namespace, so that the "network and access" reset can leave it alone), created the first time the access point is needed,
  written and read back before the access point starts or a screen shows it. Identical after a reset, a power cut and an
  app-only reflash (*seen*), never logged (*seen*, 0 occurrences in the captured logs). `ap_identity_regenerate()` is still not
  called: the factory reset (slice 2b) erases the key instead, so that the next opening draws a new one with the radio
  running (see "Gestures and resets"). The password is drawn after the station is started
  (`wifi_sta_is_started()`): `esp_random()` is a true random source only while the radio runs.
- **Screen**: `draw_screen_wifi_pairing()` (the designed `system/wifi_pairing.c`: SSID, password, QR). Its PASSWORD column moved
  from x 269 to 298 for the longer name. Legible and not cut (*seen*). Old `wifi_config.c` is no longer called.
- **Opening (O4).** First boot of a board that never joined a network: opens by itself, as before (*seen*). After a failure,
  on a press only: `CONFIG_BEGIN_ISR` waits for the station, at most `SETUP_STA_WAIT_MS` = 20 s, and stops at the first
  `WIFI_STA_CONNECTED_BIT` or `WIFI_STA_FAIL_BIT` (retries used up; both bits are cleared when the Wi-Fi starts); if `wifi_link`
  is not CONNECTED then, `wifi_ap_open()` opens AP+STA, drops the attempt if it is still running, shows the screen and the
  window is `SETUP_AP_WINDOW_MS` = 5 min, extended by `timeout/extend` (*seen*). Measured from `CONFIG_BEGIN_ISR` (about 8 s
  after the GPIO wake, e-paper restore included; log: `station <state> after N ms of waiting`): connected 1.6 s on the home
  network; wrong password: failure 8.6 s, AP open 8.6 s, screen 12.5 s; router absent: 6 scans, failure 14.5 s, AP open
  14.5 s, screen 18.4 s; hotspot switched on late: joined at 9.3 s and at 13.5 s with no access point (*seen*). The patience
  for an absent router is the retries (6 x 2.4 s), not the 20 s: the cap only covers a slow association or DHCP. A board with
  no saved network never starts an attempt, so it should wait the whole 20 s (*read*, not tried). Station connected: nothing changes (*seen*). A boot or a timer wake with a wrong password opens
  nothing (*seen*). While the access point is open the station is on hold (`wifi_event_hold_sta()`: no connect, no retry);
  `PUT /wifi/connect` releases it.
- **End of the window** (`CONFIG_EXIT`): `wifi_stop_ap()` goes back to station only; a station not connected tries the saved
  network at once (one attempt, about 11 s with a wrong password), then the normal cycle (*seen*); a connected one is left alone (*seen*).
- **A failed `PUT connect` no longer changes `network_status`**: a configured board whose attempt failed boots on "No Wi-Fi"
  and no access point (*seen*). A board that never joined a network still opens it at its first boot.
- "No Wi-Fi" screen: one more line, "To use another network: wait 2 minutes, then press a button." (the board sleeps about 70 s
  after the screen appears, *seen*; a press while the screen is up only loads the next screen, *read*). Not the validated design.
- **Not tested**: GT911 on a board; two boards in setup mode together (SSIDs differ by construction); a phone that kept the
  old fixed `EKOS-Connect` profile; the `wifi_success` screen after a setup through the access point; a power cut while the
  password is written. The factory reset was tested in slice 2b (next section).

## Gestures and resets (slice 2b)

On `feat/board-recovery`, API 0.7.0 (no contract change). Tested on 2026-12-01 on the NEW board (MAC `44:b1:76:c6:0b:b0`),
**standard variant**, image 2 601 072 bytes (GT911: 2 615 072, compiled only; both +60 KB from the 64 px and 28 px fonts that
the confirmation screens now use). *seen* = observed on the board, *read* = only in the code.

- **Gesture** (`main/input_chord.c`, decision logic in `main/chord_core.c`, no ESP-IDF call, host test in the notes of the
  slice). Both switches held **5 s** = "network and access" reset, still held at **15 s** = factory reset (the screen is replaced),
  measured while held: 5.03 s and 15.05 s after the first sample with both low (*seen*). Then release, and ONE SHORT press
  (< 500 ms) on the **top button, switch 2, GPIO4** within **30 s** (`CHORD_CONFIRM_MS`; 15 s until 2026-12-01, which the
  user missed) confirms; the other button, a longer press, both buttons again, or 30 s without a press cancels (*seen*, each)
  and the screen that was up is drawn again (a widget screen: 17 s; a system screen such as the pairing one: 4 s). The 30 s
  start when the screen is on the display AND both buttons are up (*seen*: 29.95 s from the screen to the cancel; a confirm
  26.5 s after the screen was accepted). The guards that wait for a gesture to end follow it: `INPUT_CHORD_WAIT_MS` and
  `UI_MODAL_WAIT_MS`, 120 s (worst case about 72 s, computed). One button held alone does nothing (*seen*: 13.9 s and
  31.4 s), nor both for 4.4 s (*seen*).
- **Independent of the input task.** `input_manager_task.c` (classification at release, `handle_switch_1/2`) is unchanged,
  except one line: `input_event_task` drops an event whose press belongs to a gesture (`input_chord_swallow()`), so the confirm
  and cancel presses do not also change screen or end the config session (*seen*, `event dropped`). A task of its own
  (`chord`, 50 ms, priority 5) samples GPIO3/4 always, including while the input task is suspended (from `CONFIG_EXIT` until the
  end of the wake path of `CONFIG_BEGIN_ISR`, 8 to 28 s after a wake): the hold counts from the wake-up. A second task
  (`reset_ui`) draws and runs, so the sampling never waits for the e-paper.
- **From sleep** (*seen*): the power manager no longer waits for the release when BOTH buttons are low at the wake-up
  (`disable_gpio_wakeup()`: one button alone still waits, as before). Wake at t0, gesture at t0+5.0 s, e-paper basemap restored
  at t0+7.4 s (`ui_display_ready()`: nothing is drawn before), confirmation on the display at t0+11.4 s. `CONFIG_BEGIN_ISR`
  waits for the gesture to end (`input_chord_wait_idle()`) before the Wi-Fi wait and the setup screen, and the power manager does
  not sleep during a gesture.
- **Boot ghosts.** The two phantom `INPUT_EVENT_LONG_LONG` at every cold boot come from `input_manager_task.c`: `prev_event_type`
  is zero-initialised and 0 is `INPUT_EVENT_PRESS`, so the first poll sees a release with `press_start_ms == 0` (*read*, not
  changed, they only log). The detector starts DISARMED at every start and needs both buttons seen released for 300 ms.
- **OTA**: a hold during an OTA session (`ota_context_get_status().in_progress`) is refused, once, for the whole hold (*seen*,
  19.7 s with an open session: `gesture refused`, no screen). Config window and setup access point: the gesture works.
- **What each reset does** (`main/board_reset.c`, header `board_reset.h`). Nothing is erased when the user confirms: the code
  writes a marker (NVS namespace `board_reset`, key `pending` 1 or 2, key `tries`), shows "Resetting...", and restarts.
  `board_reset_resume_pending()`, first thing in `app_main()` after the LittleFS mount and before any task, does the erase and
  clears the marker last (*seen*: all steps in about 0.1 s at boot + 1.6 s). Steps, each idempotent: `network_status` -1 (the
  board comes up "not configured" and opens its setup AP by itself, the first-boot path), `wifi_info` namespace erased, the
  Wi-Fi driver's own cache (`nvs.net80211`, which keeps a copy of the SSID and password) erased, authentication `DISABLED` with
  a new token (`nvs_auth_config_set_defaults`: `esp_random()` without the radio, like the first-boot token). Factory reset
  adds: active screen 0, `ap_setup/password` erased (a new one is drawn at the next opening: *seen*, new fingerprint, phone
  with the old password refused), `device_name` "EKOS" and `hostname` "ekos.local" (what `device_info_load()` falls back to; a
  board without a production serial used to get `EKOS-<MAC>`), every file of `instance/`, the `widget_index_screen_N.json`
  lists, `screens_schedule.json` and `.tmp` leftovers (`lfs_erase_user_data()`; `.gitkeep` and `template/` stay). Never touched:
  `device_info/serial` (written at production), `fw_version`, the PHY calibration, `ektest` (production test firmware).
  A reset that fails 5 boots in a row is given up (marker dropped, logged).
- **Seen**: network reset keeps the name, widgets, schedule and the AP password (same NVS fingerprint, same `nvs.net80211`
  AP entries, phone joined); forgets the network; new token, mode `disabled`; setup through the AP afterwards works. Factory
  reset: name `EKOS`, no widget, no schedule, serial and calibration intact, 6 templates "up to date". Power cuts: on the
  confirmation screen (nothing erased); after the marker, before the restart; in the middle of the LittleFS erase (3 files
  removed): each time the next boot finished the reset, no boot loop. Two more interruptions were RTS resets, not power cuts
  (opening the serial port resets this board): after `network_status`, and before the marker is cleared.
- **Not tested**: GT911 on a board; a battery board; a production serial `EK-nnnn` (the board had `S3-<MAC>`; the code never
  writes it, and the name staying `EKOS` shows `device_info` was not regenerated); a hold that is still on when the input task
  resumes (the swallow rule, *read* and host-tested); a gesture during a timer wake, the first boot or the Wi-Fi wait of a slow
  router; two boards; the reset giving up after 5 tries; a power cut INSIDE one NVS write.
- **Temporary test build** for the cuts: pauses of 150 s at each point, patch kept outside the repo
  (`~/ekos-recovery/s2b/tools/cut-test-TEMP.patch`), never in a commit.
- Found on the way, not from this slice: a widget placed on a screen that is not the active one and never drawn
  (`simple_date` on screen 0, active screen 1) panics at the first update cycle (`widget_date_update`, `simple_date.c:126`,
  `child` NULL), like the erase-undrawn-widget panic of "Known issues".

## Wi-Fi rejoin during the configuration window (fw#72)

On `fix/wifi-rejoin` (from `dev` `77c79da`), API unchanged. *read* = in the code, *host* = host test, *seen* = on a board. Nothing here was
*seen* yet: the board test is the procedure written in the change's `PLAN.md`; replace this paragraph with what it showed.

- **Cause (read, `components/wifi/event.c`).** The `STA_DISCONNECTED` handler gives a lost link `WIFI_STA_MAX_RETRY` = 5 retries (5 scans after a
  loss, 6 at a boot, where `STA_START` makes the first), then records the failure (`wifi_link_attempt_failed()`, `WIFI_STA_FAIL_BIT`, `s_retry_num`
  back to 0) and stops. Nothing called `esp_wifi_connect()` again: the config window (`DEFAULT_TIMEOUT_MS`, an hour) has no Wi-Fi code, `CONFIG_EXIT`
  tries once through `wifi_stop_ap()`, and the power manager and the update manager only run after it. A board that lost its router in a window
  stayed off the network until the window ended or the board restarted. The hypothesis of the issue held. `WIFI_STA_CONNECTED_BIT` is not
  cleared by a disconnection (read): it stays set after the loss, until an attempt starts and clears it.
- **Rule** (`wifi_rejoin_policy.c`, pure C; `wifi_rejoin.c`, timer and attempt). While the window is open (`wifi_rejoin_config_window(true)` in
  `CONFIG_BEGIN`, `CONFIG_BEGIN_ISR` after the access-point decision, `CONFIG_BEGIN_POST_UPDATE`; `false` first in `CONFIG_EXIT`), a station that gave up
  (`event.c` failure branch, and the 40 s watchdog of `wifi_link.c`) arms an `esp_timer`: first round 30 s after the failure, then 60 s, then every
  120 s (`WIFI_REJOIN_FIRST_MS`, `WIFI_REJOIN_MAX_MS`) until it is joined or the window closes. A round is ONE `esp_wifi_connect()` on the network the
  driver holds (`wifi_event_single_attempt()` uses up the handler's retry budget, so a failed scan is recorded at once: about 2.4 s of radio per round,
  not 6 scans). The attempt clears both bits, calls `wifi_link_attempt_begin()`, and ends through the existing handler (`GOT_IP`, or the failure branch).
  No round (the timer waits, or stops) while: the setup access point is open or the station is on hold (`wifi_ap_is_open()`,
  `wifi_event_sta_is_held()`: the access point stays as it was, slice 2), an attempt is running, a network switch is in progress, or the station is
  linked and waits for an address (lwIP's DHCP client goes on by itself: not forced). Outside a window nothing is armed, so a sleeping board is not
  woken, and a timer wake stays one attempt per cycle. `clean_stop_wifi()` disarms. `GET /wifi/status` shows `connecting` during a round, then `failed`.
  A wrong stored password is tried the same way (an authentication failure is no reason to stop: a router that just started gives one too).
- **Host tests**: `sh src/components/wifi/tests/host/run.sh` (`-v` prints the timeline), gcc, ASan + UBSan. (1) The real policy against a MODEL of
  the handler and the driver (not the firmware): the router off 10 minutes during a window (rounds at +30, +60, then every 120 s, back 110 s after
  the router; the control without the change never comes back), the window that closes, the access point open (hold or not), a window that opens on
  a lost link, a blip shorter than the retries, linked without an address, a switch in progress, flapping (the backoff starts again), a stray
  timer: 126 checks. (2) The real `wifi_rejoin.c` and policy with ESP-IDF replaced by `tests/host/shim/` and stubs (a virtual `esp_timer`): the
  order of the calls of a round (single-attempt budget, bits, `wifi_link_attempt_begin()`, `esp_wifi_connect()`), what starts and stops the timer, no
  call to the radio when no round is wanted: 40 checks. 13 mutations of the policy and 12 of the glue are each caught. The shim `wifi.h` repeats the
  signatures the glue uses; the real header is checked by the firmware build.
- **Built** on 2026-12-19 (IDF 6.0.1, fresh build dirs `rejoin-gt911` and `rejoin-std`, the standard one with `sdkconfig` alone): both compile, 18 distinct
  warnings each (the base, none in the files of the change), `ekos.bin` 2 974 240 bytes (0x2d6220, GT911, 52.7% of the 6 MB slot free) and 2 954 368 bytes
  (0x2d1480, standard, 53.0%); `src/sdkconfig` is not rewritten.
- **Read, not seen**: the HTTP server is not restarted by a rejoin and keeps its sockets (`esp_http_server` binds `INADDR_ANY`, `httpd_main.c:373`);
  mDNS switches its station interface off at `STA_DISCONNECTED` and back on at `IP_EVENT_STA_GOT_IP` (`espressif__mdns/mdns_netif.c:220-262`), so `ekos.local`
  should answer again after a rejoin.
- **Not checked**: everything on a board. In particular that `esp_wifi_connect()` right after a router comes back joins (a router that just started may
  refuse the first rounds: the next one is 2 minutes away at most), the address the router gives back (the "Config mode" screen is not redrawn: it shows
  the address of the session start; widget data are not fetched after a rejoin, the update manager only runs at the end of the window), the standard
  variant on a board, the energy of an hour of rounds (about 2.4 s of scan every 2 minutes at the cap), and a rejoin with `esp_wifi_connect()` failing
  with something other than `ESP_ERR_WIFI_CONN` (host only).

## Clock source and the time given by the app (fw#68)

On `feat/time-offline` (from `dev` `cf8fe3f`), API 0.10.0 (additive). *read* = in the code, *host* = host test, *journal* = the permanent serial logs of
2026-12-06 to 12-19, *seen* = on a board. **Nothing of the new route and of the SNTP change was seen on a board yet**: the night on a LAN with no route to the
Internet (a phone hotspot with mobile data off) and its protocol are in `~/ekos-recovery/time-offline/PLAN.md`; replace this paragraph with what they show.

- **A valid time** is `gettimeofday() >= 1 000 000 s` (`widget_schedule_time_is_synced()`, `CLOCK_VALID_MIN_S`): a test of the clock, not of a source, and it stays true
  until the clock is lost (read). A software restart keeps the time (journal: reset reason 3, 2026-12-09); a power-on or an EN/RTS reset loses it (journal: reason 1,
  "no time yet"). Opening the serial port resets the board, so `POST config/reboot`, an OTA and a flash through the port do not test "a board with no time".
  Light sleep keeps it (`CONFIG_ESP_TIME_FUNCS_USE_RTC_TIMER=y`; the FreeRTOS ticks do not run in it, `esp_timer_get_time()` does).
- **Who sets the clock**: SNTP, at every `IP_EVENT_STA_GOT_IP` (boot, the timer wakes whose widget needs the network, a press, the window after an OTA), and
  `POST /api/system/config/time`. Nothing else calls `settimeofday()` (read). A board whose widgets need no network is resynced at boot and presses only.
  Without a valid time the update manager asks for a Wi-Fi attempt after 5, 10, 20, 40, then every 60 minutes, without end (`TIME_RETRY_*` in `main.h`, unchanged:
  Raphaël, 2026-12-20, to be decided after the night test).
- **`components/clock_source/`**: `clock_source_core.c` (pure C, no ESP-IDF call: range, the SNTP guard, the state, what the board says) and `clock_source.c` (the clock, a
  mutex, `RTC_NOINIT_ATTR` state `{magic, source, set_epoch, seal}` that survives a software restart, an OTA and light sleep and is ignored after a power cut, which also loses the
  clock). `clock_view()`: no valid clock = `none`; a valid clock and a valid state = its source and its age (`now - set_epoch`, 0 when the clock was moved back); a valid
  clock with no valid state (set by a firmware that did not know sources, or the state was lost) = `sntp` with no age, and the POST is then accepted. The layout and the seal of the state are
  pinned by the test (an image keeps it across an OTA). The range is 2026-01-01 .. 2100-01-01 (excluded), the guard `CLOCK_SNTP_GUARD_S` is 24 h: a POST is ignored (`applied:false`)
  while SNTP set the clock less than 24 h ago. Nothing is written to flash.
- **`GET`/`POST /api/system/config/time`** (`cfg_time.c`, `cfg_time_body.c/h`): `{"source","epoch","age_s"[,"applied"]}`, `epoch` and `age_s` absent when the board cannot say; the
  body of the POST is one flat JSON object with a numeric `epoch` (a string, milliseconds, an infinity or a nested body are 400, plain text like the other settings). Token needed while
  authentication is enabled, none while it is disabled, so it works through the setup access point: default deny, nothing added to the table (the host test of the table lists the route).
  Read-only check on a board in a config session: `curl -sS -m 10 http://<device-ip>/api/system/config/time` (with the token header when authentication is enabled), `{"source":"none"}` or
  `{"source":"sntp","epoch":...,"age_s":...}`; a firmware older than 0.10.0 answers 404.
  After a set, `widget_manager_clock_changed()` redraws the widgets that show the time of day like a timezone change does, and remembers the request when a refresh is running (the
  `all_due` job of the end of a session waits up to 20 s per widget for a connected station, which a board in setup mode never has) to do it when that job ends (read, not seen).
- **SNTP (defect D1, `SNTP.c`)**: `init_sntp()` used to wait up to 10 s in the system event task and, after a failure, left its client alive: the following sessions logged
  `esp_netif_sntp already initialized` (journal: 3 times) and a late answer set the clock without the timezone, the log line and the timestamp. Now it starts the client and returns; every
  success, a late one too, goes through `sync_cb` (`clock_source_note_sntp()` in the tcpip task, the rest in the system event task), a one-shot timer logs
  `Failed to update system time within 10 s timeout` once, and `clean_stop_wifi()` ends the client (`stop_sntp()`). `esp_netif_sntp_deinit()` runs a function in the tcpip task: never call it from `sync_cb`.
  `CONFIG_LWIP_SNTP_STARTUP_DELAY` adds up to 5 s before the first request, and the lwIP retries (15 s doubling) count FreeRTOS ticks, which stop in light sleep.
- **Log lines** (INFO, tag `CLOCK`): one at each start and each wake-up, `CLOCK: epoch=<s.ms|-> source=<none|sntp|app> age_s=<n|-> (boot|timer|button)`, and `CLOCK: set by SNTP: epoch=<s>` /
  `CLOCK: set by the app: epoch=<s.ms> (was <source>)`. `~/ekos-recovery/time-offline/clock-drift.py` reads them from the permanent log and gives the offset to the machine and the drift per
  stretch between two settings. Whether the line stays in a shipped version was left open (Raphaël, 2026-12-20).
- **Drift**: the 32 kHz crystal is present on the delivered boards (**confirmed by Raphaël on 2026-12-20, not measured here**; `CONFIG_RTC_CLK_SRC_EXT_CRYS=y`), so about +-2 s/day (the
  datasheet order of magnitude for +-20 ppm, not measured). The app giving the time again is a comfort, not a necessity; the board does not correct its own drift. The `PLAN.md` protocol measures it.
- **Host tests**: `sh src/components/clock_source/tests/host/run.sh` (533 checks, ASan + UBSan; `... run.sh mutate`: 27 mutations of the rule, each caught),
  `sh src/components/HTTP_server/tests/host/run.sh` (the body and the answers of the route: 142 checks in the third of its three test programs, 5 mutations of the body spot-checked),
  `sh src/components/ota/tests/host/run.sh` (the route needs the token), `sh src/components/wifi/tests/host/run.sh` (SNTP.c against stand-ins of `esp_netif_sntp`, the event loop and
  `esp_timer`: 65 checks, 12 mutations of the file spot-checked). Every host test script of the tree passes (29 scripts, 2026-12-20).
- **Built** on 2026-12-20 (IDF 6.0.1, fresh build dirs `final-gt911` and `final-std`, the standard one with `sdkconfig` alone, which has no `CONFIG_USE_GT911`): both compile, 18 distinct warnings
  each (the base, none in the files of the change), `ekos.bin` 2 977 952 bytes (0x2d70a0, GT911, 53% of the 6 MB slot free) and 2 958 160 bytes (0x2d2350, standard); `src/sdkconfig` is not rewritten.
  The test image of the night (`~/ekos-recovery/time-offline/images/`) is `dev` plus the `CLOCK:` lines only, GT911, 2 975 296 bytes.
- **Not checked**: everything on a board for the route and for D1 (a board with no route to the Internet, a hotspot with mobile data off, the real drift, the log lines under load); a POST
  while a refresh is running (read only); the standard variant on a board; a POST through the setup access point (read: allowed while authentication is disabled); the energy of the retries
  with no time (estimated 20 to 45 s of radio per cycle, the median of a normal session being 9 s in the journal).

## Touch wake-up and touch window (`CONFIG_EKOS_TOUCH_WAKE`, API 0.11.0)

On `dev` (commits `fc20522` to `f15da15`), GT911 boards only, **built in by default, and off for the user until the app turns it on**. *host* = host test, *read* = in the code,
*seen* = on the desk GT911 board, 2026-12-22 and 23. The evaluation, the measures and the reports of each lot are in `~/ekos-recovery/touch-wake/` on m2
(`PLAN.md`, `MESURES.md`, `lot1` to `lot4`: `REPORT.md`, `BOARD.md`), in French.

- **What the user gets.** Nothing until the user turns the setting on in the app: it is off by default, so only who turns it on pays the energy. Then, in the hours chosen in the app (`GET`/`POST /api/system/config/touch-wake`, up to 8 ranges `HH:MM` to `HH:MM` or `24:00`, optional `days`,
  a range may pass midnight, in the board's local time), a touch on the screen wakes the board from its light sleep. An accepted touch opens the **touch window**:
  the screen is restored, the touch panel works (side bar, `http_button`), there is no Wi-Fi, no HTTP server and no "Config mode" screen (that stays the job of the
  switches). The window ends 30 s after the last counted touch or after 5 minutes, the Wi-Fi is stopped if a widget started it, and the board sleeps again for the
  REST of the timer it was in (a timer that fell due meanwhile is taken as a timer wake-up, a switch pressed meanwhile as a button wake-up: a normal config session).
- **Option.** `CONFIG_EKOS_TOUCH_WAKE` (`components/touch_wake/Kconfig.projbuild`, depends on `USE_GT911`, **`default y`**: the GT911 build that ships has the code, the standard one
  has not) with `CONFIG_EKOS_TOUCH_WINDOW_IDLE_S` (30, 2 to 600) and `CONFIG_EKOS_TOUCH_WINDOW_MAX_S` (300, 5 to 3600); the durations are not in the API. **Built in is not listening**:
  the stored setting is off with no range until the app turns it on (Raphaël, 2026-12-23: "activable dans l'app", off by default, never on by default because it costs too much).
  With the setting off `touch_wake_sleep_begin()` puts the controller to sleep before every sleep (and whenever it does not listen: outside the ranges, no time, low battery, lock).
  **That did not work in the first release image** (*seen*, Raphaël, PPK2, 2026-12-24): with the setting off the board stayed at about 6.5 mA, the Green level, and touches were still
  seen by the controller. Cause (*read* in the datasheet and `goodix.c` of Linux, confirmed on the board by the fix): the `0x05` command was sent right before `esp_light_sleep_start()`, which
  isolates INT within a millisecond, and a rise of INT less than 58 ms after the command wakes the controller again (the code before the feature sent it at `CONFIG_EXIT`, seconds
  earlier: 1.40 mA). Fix: `gt911_enter_sleep()` holds INT low 100 ms after the command (see "Driver"). With it (*seen*, Raphaël, PPK2, 2026-12-24): 1.4 mA with the setting off
  after a cold boot, 6.5 mA once turned on (a touch wakes the board), 1.4 mA again once turned off. Without the option (`# CONFIG_EKOS_TOUCH_WAKE is not set` in an overlay file, or the standard
  variant) the board behaves as before and the route answers `available: false` (`touch_wake_sleep_begin` is not in the library, checked with `nm`). Still compiled in, whatever the option:
  the driver's idempotent `gt911_enter_sleep()` and `gt911_exit_sleep()` and the RST pad kept as it is awake (high) in light sleep (`gpio_sleep_sel_dis()`, GT911 builds), the on-demand hook of
  `http_button` (never offered without a window), `stop_wifi_station()` of the power manager, the route and its NVS store. The committed `src/sdkconfig` does not mention the option, so the default
  applies in a fresh build dir; a working `src/sdkconfig` that says `# CONFIG_EKOS_TOUCH_WAKE is not set` (Raphaël's did on 2026-12-23) overrides it: add an overlay file holding
  `CONFIG_EKOS_TOUCH_WAKE=y` after it (`-DSDKCONFIG_DEFAULTS="sdkconfig;sdkconfig.gt911;/abs/path/touch-wake.defaults"`) in a new `-B` dir.
- **Route and storage** (`components/touch_wake/`, `HTTP_server/api/system/config/cfg_touch_wake*.c`). Pure core `touch_wake_core.c` (validation, `in_range`,
  `next_change` in epoch seconds over 8 days, DST), store `touch_wake_store.c`: NVS namespace `touch_wake`, key `cfg`, one versioned blob of `3 + 5 n` bytes (43 at most);
  absent, damaged or of an unknown version is "off, no range", never an error that stops the board. The factory reset erases it, the network reset keeps it. The body is read
  on the heap, 2048 bytes at most (`HTTP_BODY_MAX_TOUCH_WAKE`, Raphaël 2026-12-23: a full list of 8 ranges x 7 days is 691 bytes compact and 1535 with 2 spaces of indentation,
  2245 with 4 is refused). The token is needed while authentication is enabled (default deny, nothing in `http_auth_policy.c`). `active` and `inactive_reason` come from
  `touch_wake_decide()`: on, a range open now, a valid time (`no_time`), a controller that works (`touch_error`), battery level NORMAL, USB included (`battery`), else `outside_range`.
- **Listening** (`touch_wake_sleep.c` pure, `touch_wake_power.c` glue, `main/power_manager_task.c`). Before each light sleep `touch_wake_sleep_begin()` arms the GT911 (or puts it
  to sleep) and cuts the timer at the next bound of the ranges. A touch or a bound is a **mini-wake**, not a cycle: no screen, no Wi-Fi, no battery read, the board sleeps again for
  the rest of the timer (a bound less than `TOUCH_WAKE_BOUND_SLACK_MS` = 60 s before the end is left to the timer itself). A switch beats everything. At each touch wake-up
  a pre-filter reads `0x814E` (`gt911_peek()`): no point (`no point`), more than 2 points, bit 6 "large detect" (a palm) or a size of `TOUCH_WAKE_MAX_SIZE` = 80 or more are refused
  (`too many points`, `large contact`). A **lock** stops the listening until the next timer wake-up or switch: 16 touch wake-ups in 10 s, or 3 refusals to arm in 60 s. Two values
  that rest on little data and are Raphaël's to confirm: the size 80 (fingers read 9 to 78, a palm without bit 6 read 73, 88, 90 and 94) and the two limits of the lock.
- **Driver** (`touch_gt911/gt911.c`). INT is GPIO48, active low, a pulse of 15 ms every 15 ms while a finger is down (*seen*, logic analyzer); the wake source is the low level
  with the GPIO interrupt off (a storm otherwise); `gt911_wake_arm()` drains `0x814E` until INT is high (300 ms at most: a light sleep refuses to start when its source is already due).
  `gt911_enter_sleep()` and `gt911_exit_sleep()` are idempotent (a reset makes the controller recalibrate: never on one that is awake). `gt911_enter_sleep()` keeps INT an output, low,
  for `GT911_SLEEP_GUARD_MS` = 100 ms after the `0x05` write (the controller wakes again if INT rises less than 58 ms after the command: datasheet, and `msleep(58)` in Linux `goodix.c`),
  so that a light sleep can follow at once, and a write that failed is tried again by the next call (`s_sleep_sent`); the first call takes about 150 ms, the next ones nothing. The controller stays in its low-power
  scan (Green): **+5.12 mA** against asleep (6.52 against 1.40 mA, PPK2, one board; datasheet 3.3 mA), about 5 mAh per hour of range, 120 mAh a day for a range of 24 h.
  `gt911_touch_count()` counts the reads that found a point (a tap gives about 3), `gt911_wait_rest()` returns once 5 reads in a row, 10 ms apart, report no point with INT high.
- **Window** (`main/touch_window_run.c`, rules in `touch_wake/touch_window.c`, pure). The finger that woke the board must leave within 1.5 s (`gt911_wait_rest()`), else no window
  (`the finger that woke the board is still on the screen after 1500 ms: no window`): its release would click the widget below. A touch seen while the screen manager is busy
  (`screen_manager_is_idle()`) does not count: the high voltage of a refresh may make the controller report touches that are not there (not measured, see below). One low sample
  of a switch ends the window. The end waits for the widgets that hold the network (45 s at most), stops the Wi-Fi (`stop_wifi_station()`, shared with the sleep prelude), waits for
  the screen manager and the e-paper, then holds the controller and sleeps the e-paper. **`touch_window_offers(cause)` is the one extension point** for what a window offers
  (a new wake cause, a wake-up sign, the HTTP server): nothing else should decide it. `http_button` asks for the network at the click (`wifi_on_demand`, `components/wifi`: one atomic
  word, an offer and a number of holds; `start()` only asks, the window task starts the station) and still waits 15 s for the connection itself.
- **Log** (tags `TOUCH_WAKE`, `TOUCH_WINDOW`): `sleep N ms (asked M): listening`, `touch wake-up #N: accepted (status 0x81, 1 point(s), size S, INT low)` or `rejected: <reason>`,
  `window open: 30 s without a touch, 300 s at most, offers 0x1`, `touch #N at +S s` (one line a second at most), `a widget asked for the network: starting the Wi-Fi`,
  `window over: <reason>, N touch(es), M seen while the e-paper refreshed`, `Wi-Fi stopped`, `window closed after N s`.
  `~/ekos-recovery/touch-wake/lot3/analyse-window.py LOG "FROM" "TO"` lists the windows of the permanent log.
- **Host tests**: `sh src/components/touch_wake/tests/host/run.sh` (core 570 553, store 70, sleep 39 562 and window 18 478 checks, ASan + UBSan; `run.sh mutate`: 126 mutations,
  each caught), `sh src/components/wifi/tests/host/run-on-demand.sh` (90 checks, 12 mutations), `sh src/components/HTTP_server/tests/host/run.sh` (the body and the access of the route).
  All 35 host scripts of the tree pass (2026-12-23). The sleep test replays the power manager's loop over a week (several cycle lengths, UTC, Kolkata, Paris).
- **Built** on 2026-12-23 with the shipping changes (option on by default, `CONFIG_WIDGET_STOCK_CHART=y` in the committed `sdkconfig`; IDF 6.0.1, fresh build dirs, the tracked `sdkconfig` read as it is
  and not rewritten, 35 to 36 s each): GT911, the way the CI builds it, `ekos.bin` 2 975 584 bytes (0x2d6760, 52.7% of the 6 MB slot free), standard 2 947 792 (0x2cfad0, 53.1%), GT911 with
  `# CONFIG_EKOS_TOUCH_WAKE is not set` 2 968 096 (0x2d4a20, 52.8%: the option is +7 488 bytes). 17 distinct warnings each (the base, with the tracked `sdkconfig` and not Raphaël's modified one,
  which gives 18), none in a file of the feature or of `stock_chart`; `touch_wake_sleep_begin` is in the library of the first and not in the one of the third (`nm`).
- **Seen on the board** (GT911, 2026-12-23, authentication disabled): the route, 275 checks, 0 failure; the arming and the wake by GPIO48 (13 of 13 short touches accepted, two
  fingers accepted, three refused, a palm refused 3 times out of 3, a finger that stays stopped by the lock in 1.7 s and 9 s, the timer on time, the timer cut at 03:00:01 to the
  second); after a touch the window of 30 s without Wi-Fi (a), a tap on the side bar that changes the screen (b), `http_button` through the Wi-Fi started and stopped by the window,
  the request received by a server of the LAN (c), a switch pressed in the window that opens a normal config session in 12 s (f). 0 panic and no `E (` line apart from
  the connection refused in the first try of c (a firewall).
- **Soak on USB** (2026-12-23 16:20 to 2026-12-24 09:59, **17.6 h**, stopped before the 24 h planned, GT911 board, the lot-3 image, setting on 00:00 to 24:00, nobody touching it, `~/ekos-recovery/touch-wake/lot4/analyse-soak.py`):
  1 075 timer wake-ups and 1 074 sleeps with the listening armed (13.2 h of listening), every sleep granted as asked, 0 boot or reset, 0 panic or watchdog, 0 `E (` line, 0 `Incorrect wakeup source`,
  **0 touch wake-up, so 0 stray one, 0 window, 0 lock**; 2 `epd_wait_flush_complete: TIMEOUT` at the end of a cycle (the same warning as on 2026-12-20 and 12-22, days with no listening).
  The run says nothing about the arming still working at its end (nobody touched the screen); the touches of 2026-12-23 are above.
- **Not seen / not checked**: a soak of 24 to 72 h, one in the hours of use of the room, and one on the battery alone (and the average current of either),
  the current of the build without the option (never measured), the current of a window (about 135 mA estimated, from 30 s to 5 min),
  the noise of the e-paper refresh on the controller (the rule counts the touches ignored so that it can be measured), the 300 s cap and a touch while a timer falls due (host only),
  a palm or an object left on the screen after the opening, 20 touches in a row, the standard variant on a board (the option does not exist there), a gesture of reset during a window,
  the DST on a board (host tests with glibc: newlib may choose the missing or doubled hour differently, an error of an hour at most on the day, recomputed at each wake-up).
  A first-touch replay does not exist (the touch that wakes the board is lost, decision D4); the app side is not done.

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

## Widget templates and instances

Each widget has one template, `src/littlefs/template/<widget_type>.json`: the source of truth for
its default size and position, `update_interval` and `update_schedule`, `requires.wifi` and the typed
list of its `settings`. The format (`schema: 1`) is the JSON Schema
`api/schema/widget-template.schema.json`; readers ignore the keys they do not know. The file name is
the `widget_type` (`gen_widgets.py` raises an error otherwise: read in the script, not triggered).

- `gen_widgets.py` lists the widgets from `components/widgets/widget/*.c`, in the alphabetical order of
  `widget_type`, and generates `Kconfig.projbuild` (tracked, rewritten at each configure),
  `widget_autogen.h` and `widget_autogen.c`. The enumeration `WIDGET_TYPE_*` is internal: it is neither
  stored nor sent. The screen lists (`/littlefs/widget_index_screen_N.json`) store
  `{"widget_type": "<name>"}` and keep their order across restarts (seen on 2026-11-29).
- A widget is built in when `CONFIG_WIDGET_<NAME>=y` is in `src/sdkconfig`: `components/widgets/CMakeLists.txt`
  reads that tracked file, not the `sdkconfig` of the build dir, to choose the widget sources and
  the embedded templates (read in the file, mismatches not tried).
- The templates of the compiled widgets are embedded in the app image (`EMBED_TXTFILES`, table in the
  generated `widget_autogen.c`). `widget_templates_sync()` runs in `setup_persistent_state()`, right
  after the LittleFS mount and before the widgets are loaded. It creates `template/` and `instance/` if
  missing, writes a template only when the file is missing or different (`write_file_lfs()`: temporary
  file, then rename), removes every other file of `template/`, and rewrites the catalogue index
  `widget_template_list.json` only when it changed. It never touches `instance/`, the screen lists or the
  schedule. Seen on 2026-11-29 on a board with the old image: 2 templates removed at the first start,
  nothing written at the next ones, 1 template written after an app with a changed template was flashed.
  Not tried: a power cut during the sync, a blank LittleFS.
- Loading (`init_widget_from_template()`, at every start): the template is validated (`schema` 1,
  `widget_type` equal to the file name, `size`, `position`, a parsable `update_interval`, `settings` entries
  with a string `key` and a string `default`); each setting becomes one key/value pair, the default as
  value, that the C code of the widget reads with `widget_config_list_get_value(widget->config, "<key>")`;
  `requires.wifi` gives the `WIFI_REQUIRED` flag. A refused template is logged and its widget is not
  registered (read in the code and in the generated `init_widget_list()`, not seen on a board).
- The instance, `/littlefs/instance/<widget_type>.json` (`api/schema/widget-instance.schema.json`), is
  written by each `PUT /api/ui/widgets` that reaches a widget and holds only what the user chose:
  `position` and `size` always, `update_interval` and `update_schedule` when they differ from the
  template, `config` only for the non-`internal` settings whose value differs from the default. There
  is none before the first PUT (log: `no instance yet, template defaults`). ERASE keeps it. A `config`
  key that the template does not declare, or marks `internal`, is ignored with a
  `widget_list: <name>: ignoring config key '<key>'` warning (seen on 2026-11-29, also with the payload
  shape the mobile app sends, replayed with curl). Before `fix/api-auth-methods`,
  `write_file_lfs()` printed the whole content of the files it writes, instances with their API keys included, on
  the serial port (seen on 2026-11-29), and the `PUT` handler each key and value; now the first prints the path and
  the size (`WRITE LFS: Path: ... (N bytes)`) and the second `config key '<key>' = *** (N bytes)`, never a value
  (read in the code, built, not seen on a board).
- Add a widget: from `src/components/widgets/scripts/`, `./create_widget_file.sh <name>` creates
  `include/widget/<name>.h`, `widget/<name>.c` and `src/littlefs/template/<name>.json` from `template.h`,
  `template.c` and `template.json` (the template is schema 1 with an empty `settings` list; read in the
  script, not run). Fill in the template and the draw, erase and update functions, and add
  `CONFIG_WIDGET_<NAME>=y` to `src/sdkconfig` (see above; not tried). A `settings` entry marked
  `internal` is a constant the widget reads and the user cannot set.
- Widget frame (2026-12-09, Raphael's decision): the box of every widget has a 4 px black border on its right and
  bottom sides, to structure a screen with several small widgets. It is applied by ONE helper,
  `widget_frame_apply(box, w, h)` (`widgets/widget_utils/widget_frame.c`, `include/widget_frame.h`), called by each
  widget right after the size and position of its box are set, in its draw and again in its update (the size can
  cross the limit). The rule "big means no frame" lives there only, as one threshold: no frame for a box of
  `WIDGET_FRAME_BIG_W` x `WIDGET_FRAME_BIG_H` (480 x 320) or more in both directions, tested on the instance size
  (`widget->width` and `height`, not the template size). The helper keeps the content area of the box as it was
  before the call (padding compensated side by side), so a widget keeps the positions of its design: it never
  sets a border or a frame itself, and a widget that places things up to the edge must keep 8 px clear on the
  right and at the bottom (a content that reaches the last 4 px is covered, the frame is drawn above it). The
  frame is the box style, not a child object: `lv_obj_clean(box)` does not remove it. Black and opaque: on the 1-bit
  panel any opacity above zero is solid black anyway (the 30 % of the old border was black). `side_bar` has none.
  A box that had its own padding or border says so before the call (`border_width 0` and its padding, as
  `day_weather.c` does: 8 px, and 8 + `WIDGET_FRAME_WIDTH` on the right and at the bottom; `simple_date.c` sets both to 0 and places
  everything from the corner), because the LVGL theme
  adds a 2 px border to a fresh `lv_obj_create` and the helper keeps what it finds.
  Tests: `sh components/widgets/tests/host/run-frame.sh` (real LVGL, I1 display; 175 checks).
- Widget header (2026-12-22, Raphaël's decision): the header (title, day or date) comes first, then the 2 px rule,
  then the main content, so that widgets read alike. `clock` follows it since that date: the date is its header, and
  its setting `show_date` (default `"true"`) removes header and rule and centres the time alone
  (`widget_utils/clock_model.c` holds every position; `sh components/widgets/tests/host/run-clock.sh`, real LVGL).
  Not changed: `battery_display` M with its voltage still has the percentage above its rule.

## HTTP API contract

The contract is the OpenAPI file `api/openapi.yaml` in this repo (OpenAPI 3.1.0 and `info.version`
0.6.0 on `dev` on 2026-11-30 (read in the file); it was 0.5.0 on `feat/template-lot1`, uncommitted on
2026-11-29; OpenAPI 3.0.0 and `info.version` 0.3.0 when it was added, copied unchanged from
`static/openapi.yaml` in `ekos-docs`, branch `dev`). The docs repo
still serves its own copy to the public site: do not edit that repo from here; moving the docs site over
to this file comes later. Rules:

- Changes are additive only: new endpoints, new optional fields. Exception: 0.5.0 breaks the API on
  purpose (`widget_ids` removed, new template format), a decision relayed to this session on 2026-11-29
  for the time before anything ships.
- Removing or renaming a field or endpoint, or changing a field's type, is breaking and needs a
  major version bump.
- Devices in the field run different firmware versions and the app must work with firmware N-1,
  so a new field may be absent from older devices.
- Update `api/openapi.yaml` first, then the handler, then the app.

0.6.0 (commit `efbc56d`, fw#37 in part): `GET /api/system/config/device-info` also returns
`api_version` (string `x.y.z`, equal to `info.version` of `api/openapi.yaml`, read at configure time
by `src/components/HTTP_server/api_version.cmake`; the configure step FAILS if it is not a semver) and
`touch` (boolean, true for the GT911 variant). Both are optional: a firmware older than 0.6.0 does not
send them, so the app must treat them as absent. Seen on the GT911 board on 2026-11-30:
`"api_version":"0.6.0","touch":true`. Not done: the sensor list of fw#37 (BME280, BME690); fw#37 stays
open for it.

Access control (`fix/api-auth-methods`, #34, then D1 on `fix/auth-d1-and-layout-redraw`; no change of `info.version`:
0.7.0 is not released). The rule is per route AND per method, in one table,
`components/HTTP_server/utils/http_auth_policy.c` (no ESP-IDF call, checked on the host), applied by
`http_auth_guard()` (`http_auth.c`), the first call of the five dispatchers and of `widgets_put_handler` (the only
handler registered on its own besides the CORS `OPTIONS` one). Anything not in the table needs the token (default
deny). In the table, always open: `GET config/ping`, `GET config/device-info` and `GET wifi/scan`; nothing else.
D1 (Raphaël, 2026-12-02): there is NO exemption for the setup access point. While the auth mode is disabled
`check_auth()` lets everything through, so a fresh board, or one reset from its switches, is set up through its
access point with no token; once authentication is enabled `POST wifi/credentials`, `PUT wifi/connect`,
`PATCH device-info` and `PUT /api/ui/widgets` answer 401 without the token, on the access point as on the home
network. A board with authentication enabled, a lost token and a lost network is recovered by the two-switch
gesture (5 s, then one short press on the top switch): the "network and access" reset puts the authentication
back to `DISABLED` with a new token (`board_reset.c`, read; seen on the other board in slice 2b). The code that
told the access point from the home network (`wifi_ap_get_addr()`, `request_on_setup_ap()`) is gone. Spec:
global `security: bearerAuth`, `security: []` on the three open GETs, nothing else. `GET /api/ui/widgets/{name}`
answers `400` unless the name is a plain file name (`widget_name.c`). Built (both variants), host test of the rule
(`test_auth_policy.c`: 0 failure). Seen on the desk GT911 board on 2026-12-02, image installed with esptool (the
standard variant did not run on a board): with authentication enabled, through the home network, 98 requests
(112 with the destructive ones: `reboot`, `ota/*`, `config/complete`, ...) answered as the table says, 0 failure
(no token and a wrong token: 401 everywhere except the three open GETs); through the setup access point, 25 of 25
(`credentials` and `connect` included: 401 without the token, 400/200 with it); authentication disabled: 23 of 23
(everything passes, `..` and `%2e%2e` give 400); `PATCH device-info` and `PUT /api/ui/widgets` without a token
answer 401 and change nothing (the old bypass script); the safe cases of the hostile suite (h01 to h13) without a
token end in a 401 (one finding, already known: a query string on `ping` gives 401 instead of 404). 100 cold boots, 0 panic. Log hygiene:
no password, token or API key in the captured boot and PUT logs. Recovery: a board whose authentication was
enabled, with a lost network, was reset by the maintainer's 5 s two-switch gesture, opened its access point with
authentication `disabled` and a new token, and the setup through the access point worked with no token (the guard
rail of D1). Not played: the 15 s factory reset, the standard variant on a board. A route kept open must be added
to the table AND to `security` in the spec.

State from the audit of 2026-11-06 against spec 0.3.0, run on a board flashed with `fb1fc76`
(checked on a device) and compared afterwards with the code of `origin/dev` (`df97d4c`) by reading
it, without a new board test. Error responses are plain text (`Content-Type: text/html`) rather
than the JSON `{"error": ...}` the spec describes. The Bearer auth endpoints and token check that
were missing at `fb1fc76` (404) are implemented since: `check_auth()` runs in every dispatcher and
the open routes match the spec; this is on `dev`/`main` after the v0.3.0 tag, not in v0.3.0.
`firmware_version` now comes from the application description (same value as
`ota/info.current_version`, since v0.3.0). Still true in the code of `df97d4c`
(`GET /api/system/wifi/status`, a stub then, answers for real since API 0.7.0 on `feat/board-recovery`,
see "Board recovery" below): `GET /api/ui/widgets/available` returns template *file
names* (`simple_date.json`) and `/api/ui/widgets/{name}` needs that exact name, both served as
`text/html`; `GET /api/ui/widgets/shown` returns the same list as `available`;
`PUT /api/ui/widgets` always reports `"success_count":0` even when widgets were drawn. Check the
code, not the spec, before relying on any of these.

Seen on a GT911 board on 2026-11-29 (`feat/template-lot1`, requests sent without an `Authorization`
header): the catalogue
lists only the templates of the compiled widgets (6 names) and the two others answer `404`;
`GET /api/ui/screens` returns `widgets` (names, in the order of the screen) and no `widget_ids`; a `PUT`
that draws answers `{"success_count":0,"failed_updates":[]}`, one for a widget that is not compiled
answers `failed_updates: [{"id":"foobar","reason":"Widget ID not found"}]`; `GET /api/ui/screens/layout`
still returns every setting of a widget, `internal` ones and API keys included, in clear.

## Screen manager requests: a FIFO, not a notification

`notify_screen_manager(action, screen_id)` (`components/screen_manager/screen_manager_task.c`) used to send a FreeRTOS task
notification with `eSetValueWithOverwrite`, which holds ONE value: while the task was busy (a full refresh of the e-paper takes ≈ 13 s) a
second request replaced the first, so the DRAW_ONLY of the screen scheduler could be lost and the widgets of the new screen left undrawn
(the family of fw#67). The requests now wait in a FIFO of `SCREEN_REQUESTS_MAX` = 8 (`screen_requests.c`, pure C, host tests in
`components/screen_manager/tests/host`, `sh run.sh`):

- every request is served, in the order it was made; a request equal to the last waiting one (same action, same screen) is merged; when
  the queue is full the OLDEST waiting request is dropped (WARN `queue full`), which takes a burst of more than 8 requests during one refresh;
- `notify_screen_manager()` never blocks (a spinlock for a few instructions, the log is written outside of it) and is safe from the LVGL
  callback of the side bar; the waiting requests are in RAM and survive a light sleep;
- `screen_manager_wait_idle(timeout_ms)` (polls every 50 ms, holds no lock, at most 30 s) is called at the start of a cycle of the update
  manager: the board stays awake at most the time the current refresh still needs, and goes on with a WARN `still busy after` if the task is stuck;
- a stale request is still served: FORCE_REFRESH and SHOW take the screen that is active when they are served (log `request N was for screen
  X, the active screen is Y: used`), a DRAW_ONLY(N) keeps its id; the log says `request A for screen N queued (K waiting, task busy)`.

What it changes for the user: two quick presses of the buttons are two screen changes (the display ends on the last one), every
DRAW_ONLY + FORCE_REFRESH pair (scheduler, boot, end of the config window) is always served as a pair (one more full refresh at the first
boot of a board whose slot is not its stored screen), and a client that hammers `POST /api/ui/screens/active` costs one refresh per distinct
request: the app holds its buttons for 5 s (mobile-app#113).

Checked on the desk board on 2026-12-08 and 09 (GT911, image of `fix/screen-manager-notify`): a boot with a slot different from the stored
screen (`Screen id` twice, then `Switching to screen`, `Screen id` twice), buttons 1 and 2 short, button 1 long, the side bar, the end of the
config window, two presses in a row (`2 waiting`, served in order); 0 `Guru Meditation`, `queue full`, `still busy after` and `Set active
screen failed`. Not seen on the board: a full queue and a stale request (host test only). Report: `~/ekos-recovery/fw-notify/REPORT.md` on m2.

## Widgets and the display after the setup wizard (fw#70)

Cause, read in the code (branch `fix/auth-d1-and-layout-redraw`): `PUT /api/ui/widgets` queues the widgets and
`widget_manager_task` draws each one into the LVGL screen of its own screen (`display.screen[N].lv_screen`) under
`lvgl_lock`. LVGL only sends to the e-paper the screen that is **loaded** (`lv_screen_active()`). The system screens
(`draw_screen_wifi_pairing()`, `draw_screen_wifi_failed()`) build a screen of their own and load it, and
`draw_screen_wifi_success()` ("Wi-Fi connected", after the wizard) draws on that same screen; the widget screen is only
loaded by `draw_active_screen()` at `CONFIG_EXIT` (and `CONFIG_BEGIN_POST_UPDATE`), i.e. when the board goes back to
IDLE. Between the end of the wizard and that point the widgets exist (layout, JSON lists) but the display keeps the setup
screen. `POST /api/ui/screens/refresh` did not help either: it invalidates the widget screen, which is not loaded.

Fix: when the widget queue has been empty for 300 ms (`BATCH_QUIET_MS`) after updates of the active screen, and that
screen is not the one LVGL shows, `widget_manager_task` sends `SCREEN_ACTION_SHOW` to the screen manager
(`lvgl_show_screen()`: draw the missing widgets, `lv_screen_load()`, then the full refresh of
`lvgl_force_refresh_screen()`); `POST /api/ui/screens/refresh` sends the same action for the active screen. Nothing is
done when the active screen is already on the display (LVGL refreshes the changed areas by itself) or when a reset
confirmation owns the display (`ui_modal_active()`). No contract change: same requests, same answers.

Board test, 2026-12-02, desk GT911 board, image installed by OTA. The wizard itself was not replayed: a TEMPORARY hook
(never committed, patch outside the repo) draws `draw_screen_wifi_pairing("FW70-TEST", ...)` at the start of the config
state, which puts a system screen on the display as the wizard does. With the fix, a `PUT` that erases `simple_date` on
the active screen 0 logs `screen 0 changed while another screen is on the display: showing it` 0.6 s after the request,
then `SCREEN_MANAGER_TASK: Screen id: 0` and the full e-paper refresh (`update_display` twice, the last flush 11 s after
the request). A second `PUT` that draws it again, with the widget screen now on the display, logs no `showing it` and
gives the usual partial refresh. On the display (maintainer watching the board): after the erase the pairing screen
was replaced by the widget screen (the weather widget alone), and the date appeared at the second `PUT`. Without the
fix (same hook, image installed before): the pairing screen was still on the display after a `PUT` of `simple_date`.
`POST /api/ui/screens/refresh` was not tested separately (same action, read in the code).

Also seen while reading, not changed: `MAX_WIDGETS_QUEUE` is 4 and `widgets_put_handler` ignores the result of
`push_widget_update_queue()` (100 ms wait, then the widget is dropped without an error in the answer), so a PUT of more
than 4 widgets can lose some while the manager waits for the LVGL lock (the LVGL task holds it during an e-paper flush,
which takes seconds). `success_count` stays 0.

## Calendar widgets: `ical`, `calendar_view`, `google_calendar`, `apple_calendar`

- `src/components/ical/` reads a whole iCalendar feed held in memory (pure C, no ESP-IDF call, public header `include/ical.h`
  says what is understood). One VEVENT or many, folded lines, UTC / floating / `TZID` times (the `VTIMEZONE` blocks of the feed,
  the zone of the board as the fallback), all-day and multi-day events, `RRULE` (DAILY, WEEKLY, MONTHLY, YEARLY, INTERVAL, COUNT,
  UNTIL, BYDAY with a rank, BYMONTHDAY, BYMONTH, BYSETPOS, WKST), `RDATE`, `EXDATE`, `RECURRENCE-ID` (moved or cancelled
  occurrences), `STATUS:CANCELLED`. A rule it does not expand (HOURLY, BYWEEKNO, BYYEARDAY, BYHOUR, a rank in a WEEKLY rule...) leaves
  the whole series out and says so in the log: never an event on a wrong day. The feed buffer is rewritten in place; the work area is
  about 20 KB from `malloc()`.
- Host tests, from anywhere (gcc, cJSON not needed): `sh src/components/ical/tests/host/run.sh` (fixtures with hand-written
  expectations, a 3.6 MB feed, truncation at every length and random mutations of the fixtures, the POSIX zones against the C library
  of the host, largest stack frame, all under ASan and UBSan); `sh src/components/ical/tests/host/run.sh diff [cases] [seed]`
  compares the expansion with python-dateutil and `zoneinfo` on random feeds (needs python-dateutil; 12 000 cases, 0 difference
  on 2026-12-06). The feeds are synthetic.
- `widgets/widget_utils/calendar_view.c` is the drawing apple_calendar always had (a frame, the events grouped by day), moved out so
  that every calendar widget looks the same. `sh src/components/widgets/tests/host/run-view.sh` runs the old drawing (a frozen copy of
  `apple_calendar.c` of `fca14a7`) and the new one on the same events against a recording stub of LVGL and compares every call: identical.
  `widgets/widget_utils/calendar_feed.c` holds what `google_calendar` decides outside LVGL and the network (settings, address, the text
  of each state, what stays on the screen after a failed update); `run-feed.sh` tests it.
- `widgets/widget_utils/calendar_events.c` is the update cycle `google_calendar` and `apple_calendar` share (settings, address, time check, RAM
  guard before TLS, download, read, the text of each state, what stays after a failure). It owns the expanded event list (`calendar_events_t`:
  `ical_event_t` entries in PSRAM, sorted, the nearest kept) and hands it to `calendar_view`: this is the list a week view will consume. A widget
  is a thin file giving a `calendar_source_t` (a `fetch` callback and an optional `unwrap`). `sh src/components/widgets/tests/host/run-widgets.sh`
  compiles the real `google_calendar.c` and `apple_calendar.c` with LVGL and the network stubbed: both draw the same calendar with identical LVGL
  calls (7 feeds, 2 CalDAV layouts), every state, the request and the log (never the address, the account, the password or a title), the cap.
- `indoor_climate` air band (`widgets/widget/indoor_climate.c`, data and positions in `widgets/widget_utils/climate_model.c`): the band is
  in all three layout classes, anchored to the bottom of the box. Class: `w >= 400 && h >= 320` L, `w >= 400 && h >= 240` M, else S (the
  gas channel no longer matters for the class). States, in priority: no data (`--`, four empty frames), calibrating (`AIR_NOT_READY`:
  "Calibrating", four hatched frames, never a level by default), level 1 to 4 (Poor to Excellent). A sensor without a gas channel
  (BME280) gets no band in any class. The hatching is a child of each segment with an 8x8 1-bit image tiled as background. Host test of
  the class limits, the states and the positions: `sh src/components/widgets/tests/host/run-climate.sh`.
- `google_calendar` (template `google_calendar.json`): settings `ics_url` (type `url`, `secret`, not required: the next step, OAuth2
  and the Calendar API, will add optional keys to the same `widget_type`), `days_ahead` (default 7), `max_events` (1 to 32, default 16);
  `update_interval` 1 h. The feed is fetched with `https_get_limited()` (2 MB at most, the buffer is in PSRAM). The address is a secret:
  never logged, wiped after the request; `webcal://` is read as `https://`. States on the display, never "Loading..." for ever:
  `No calendar set` (empty address, shown at once), `Time not synced`, `Check the calendar address` (not an address, or the server
  answered 401, 403, 404, 410), `Calendar unavailable` (no network, server error, feed cut short, no memory), `Calendar too big`,
  `Not a calendar feed`. After a failed update the events of the last good one that are still on stay on the screen.
  An event that began before today (several days long, or over midnight) is drawn under today's title.
- `apple_calendar` (template `apple_calendar.json`): settings `caldav_url` (the calendar collection itself: there is no discovery), `username`,
  `password_or_asp` (`secret`), `days_ahead`, `max_events`; `update_interval` 1 d. It shows what `google_calendar` shows, the same way. The `caldav`
  component only talks CalDAV: `caldav_report_body()` and `caldav_basic_auth()` build the request (REPORT calendar-query with a UTC time-range,
  `Depth: 1`, sent by `https_request_limited()`), `caldav_extract_calendars()` takes the `calendar-data` of the multistatus (CDATA or escaped text,
  rewritten in place, nothing allocated) and `ical_parse()` expands it on the board: RRULE, EXDATE, RECURRENCE-ID, TZID, all-day, CANCELLED. A series
  and its moved occurrences may come in several objects of the answer: they are read as one text. 401, 403, 404 and 410 say `Check the calendar
  address`; a redirect (3xx) is not followed. The old expat parser and field-by-field reader (TZID ignored, no recurrence, first 32 objects in server
  order) are gone. `sh src/components/caldav/tests/host/run.sh` (ASan and UBSan): request vectors, synthetic iCloud / SabreDAV fixtures, and the
  parity check: every feed of the `ical` test set wrapped as a CalDAV answer (one object per UID or per VEVENT, CDATA or escaped) gives exactly the
  events of the feed itself; cut at every length and mutated answers never crash.
- The cap of the two calendar widgets, `CAL_FEED_MAX_EVENTS`, is 32 (one commit, "raise the calendar event cap from 16 to 32": reverting it gives 16 again; it holds the constant,
  the `max` of `max_events` in both templates and the tests that follow the constant; the template default stays 16). The bound lives
  nowhere else: not in `api/openapi.yaml` or `api/schema/` (`max` is any number there, the app reads the template). An empty or invalid
  `max_events` gives the cap, so 32. The lists are in PSRAM (7 936 bytes each; internal static RAM went from 19 920 to 10 208 bytes against
  dev). `calendar_view` makes 3 objects per day title and 3 per event (2 for an all-day one), whatever the widget size (the frame only
  clips): up to 194 objects for 32 events on 32 days, 101 on one day; at 780x464 4 to 7 rows are visible, at 320x200 1 or 2. On the real
  LVGL on the host (`~/ekos-recovery/apple-calendar-ical/measure`, 64-bit, so an upper bound) an event costs 1.0 to 2.0 KB of the LVGL
  pool, 64 KB for 32 events on 32 days, against the 96 KB pool (`LV_USE_ASSERT_MALLOC` is on, a failed allocation stops the task). Seen on the desk
  GT911 board on 2026-12-09 (real iCloud calendar, 36 to 37 occurrences in a window of 30 days, `max_events` 32): 32 shown, the widget builds the
  objects of all 32 and the frame clips what does not fit (5 rows visible on the screen); download 1.9 to 2.8 s, read 57 to 60 ms, draw 321 to 354 ms;
  no LVGL assertion, panic or watchdog in the 5 updates read. NOT measured: the LVGL pool use (the firmware does not log it), the worst case of
  32 different days, and the widget at its other sizes.
- Built on 2026-12-06 (IDF 6.0.1, fresh build dirs, std then GT911): both compile, `ekos.bin` 2 918 224 bytes (0x2c8750, standard,
  53.6% of the 6 MB slot free) and 2 938 512 bytes (0x2cd690, GT911, 53.3%); 19 distinct warnings each, none in `ical`,
  `calendar_view`, `calendar_feed` or `google_calendar`; the builds do not rewrite `src/sdkconfig`. All host tests of the tree pass.
- Seen on the desk GT911 board on 2026-12-06 (auth disabled, real Google "secret address in iCal format", widget on screen 1,
  images installed with `flash_window.py`): the feed is 26 KB (23 to 24 events), Google accepts `Accept: application/json` (HTTP 200,
  `text/calendar`), the events on the screen are the ones of the feed (the maintainer compared with Google Calendar on a phone: "looks
  right"); an event created in Google at 13:36 was in the feed at the first poll, 53 s later at most. A normal update cycle: download
  2.0 to 2.6 s, read 32 ms, draw 55 ms; internal RAM free 72.9 KB before the request and 28.3 KB at the lowest of the handshake (about
  45 KB used at the peak), PSRAM 8.2 MB free, 6.0 MB during the request (the 2 MB buffer), task stack never below 3.6 KB free.
- TLS to Google needs two things. (1) `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y` in `src/sdkconfig` (+ about 700 bytes of
  heap): `calendar.google.com` sends GTS Root R4 cross-signed by GlobalSign, and without it the handshake ended with `No matching trusted
  root certificate found` (seen; the option selects `MBEDTLS_X509_TRUSTED_CERT_CALLBACK`). (2) About 45 KB of INTERNAL RAM at the peak
  (`MBEDTLS_INTERNAL_MEM_ALLOC`, 16 KB in + 4 KB out buffers): while the HTTP server runs (config session) the board has only about 45 KB
  free, and the handshake failed (`mbedtls_ssl_handshake returned -0x008D`, PSA insufficient memory, 3 tries of 4) with the heap down
  to 440 bytes. The widget therefore postpones its update below 56 000 bytes of free internal RAM (`CAL_TLS_INTERNAL_MIN`): nothing is
  drawn, the update manager runs it again when the session ends (seen: 20 s after `config/complete`, success). Not checked: other
  TLS widgets in a config session (none failed in the logs kept since 2026-12-03), `MBEDTLS_EXTERNAL_MEM_ALLOC` or
  `MBEDTLS_DYNAMIC_BUFFER` as a general fix (a global choice, not tried).
- Not done on a board: a timer wake update (only boot and end-of-session updates were seen), the standard variant, the other two sizes
  (M, S), a calendar with a lot of events near the 2 MB cap, an event moved or cancelled in Google (the probe only saw a new one).

## LVGL memory pool in PSRAM (`CONFIG_EKOS_LVGL_POOL_PSRAM`)

LVGL allocates from one static pool of `CONFIG_LV_MEM_SIZE_KILOBYTES` (96 KB since the calendar cap went to 32, 64 KB before; the measurements below up to the cap paragraph are with 64), `work_mem_int` in `lv_mem_core_builtin.c`: 77 % of the
internal `.bss`. `CONFIG_EKOS_LVGL_POOL_PSRAM` (`main/Kconfig.projbuild`, default on) moves it to `.ext_ram.bss.lvgl_pool` (PSRAM)
without touching the managed `lvgl` component: `src/CMakeLists.txt` defines `LV_ATTRIBUTE_LARGE_RAM_ARRAY` for the `lvgl__lvgl` target
(it has to come after `project()`: the component is unknown while the `CMakeLists.txt` of ours run). The option is a plain static
array, nothing is allocated at run time.

Measured on 2026-12-06 on the desk GT911 board (A = pool in internal RAM, B = in PSRAM, same tree, temporary instrumentation that is
not in the repo; report `~/ekos-recovery/lvgl-pool/REPORT.md` on m2):

- Static internal RAM (DIRAM) 192 857 to 127 321 bytes (GT911), 192 421 to 126 885 (standard); PSRAM static +65 536. `ekos.bin` unchanged.
- Free internal heap with the HTTP server up (config window): 52 to 53 KB to 117 KB (`GET config/diagnostic` `heap_internal_free`:
  52 019 to 120 943 with the clean image). Wi-Fi on, no HTTP: 68.8 to 133.4 KB. Timer wake, Wi-Fi off: 131 to 195 KB.
- The Google TLS handshake needs 44.7 KB (A) and 45.2 KB (B) of internal RAM (A: 68.6 KB free before the request, 23.9 KB at the lowest; B: 106.3 and
  61.2). With the pool in internal RAM `google_calendar` postpones its update in a config session (41 KB free < 56 000, seen); with
  the pool in PSRAM it runs in the session (seen, window after an OTA, download 2.1 s, read 33 ms, draw 54 ms, same as A outside a session).
- Render and layout of a full screen (`lv_timer_handler` minus the flush callback), 6 to 8 samples each: screen 0 (clock, indoor
  climate, battery) 87 ms in A and 87.5 ms in B; screen 1 (google_calendar L) 61 to 64 ms in A, 94 to 96 ms in B (+50 %, +33 ms).
  The e-paper flush is 3.9 s and does not change, so the whole `lv_timer_handler` goes from about 3.92 s to 3.96 s. The widgets' own
  `update_data_function` is unchanged (clock 2 to 5 ms, indoor climate 183 ms, google_calendar draw 55 and 54 ms).
- LVGL pool use never went above 23.6 KB (28.8 KB once, in a press session) of the 62 KB (62 KB usable of 64 KB; about 94 KB usable of 96 KB), so the pool could have been made smaller (true for 16 events, see the 32-event cap below). Not
  measured with every widget.
- Soaks: A 42 min and B 37 min, clock every 5 minutes (8 and 9 timer wakes), B with a press session at the end: no panic, no watchdog,
  no `Flush timeout`, no LVGL memory message.
- For the calendar cap of 32 the pool is 96 KB (commit "raise the LVGL memory pool from 64 to 96 KB": one line of `src/sdkconfig`, `CONFIG_LV_MEM_SIZE_KILOBYTES`):
  +32 768 bytes of static PSRAM (`.ext_ram.bss` 193 264 to 226 032 in the standard build, `.dram0.bss` unchanged at 10 208), checked on the four builds
  (standard, GT911, and both with the card's `sdkconfig`, which has to say 96 too). Worst case of the cap (32 events on 32 different days, all with hours,
  widget 704x464) on the real LVGL on the host (64-bit, an upper bound; `~/ekos-recovery/apple-calendar-ical/measure`, `LV_MEM_KB=96 sh run.sh worst`):
  76.5 KB used, 9 KB free in a 96 KB pool (94.9 KB usable); a 64 KB pool (62.4 KB usable) fails after about 20 events. On the board (32-bit,
  about 0.55 to 0.7 of that) the same case needs about 42 to 54 KB: a margin of about 8 to 20 KB with 64 KB, about 40 to 52 KB with 96 KB, before the
  other widgets of the screen. Seen on the GT911 board on 2026-12-09 (96 KB pool, flashed image of `feat/apple-calendar-ical`, ELF pool symbol 0x18000):
  the update with 36 to 37 occurrences in the window and 32 shown was done 5 times in 22 minutes (once with the config session open, then on 4 timer wakes of 5 minutes):
  no `LV_ASSERT`, panic, reset or watchdog; draw 321 to 354 ms, Wi-Fi on 8.0 to 8.5 s per timer wake (6.5 s with 3 events and the old code); internal RAM free 121 KB (session open) and 144.8 to 145.6 KB (timer wakes) before the request, 121 KB and 144.3 to 145.1 KB after, 75.4 KB at the lowest
  (the TLS handshake, with the HTTP server up; the update guard is 56 000), PSRAM 8.09 MB free before and after (5.93 MB during the request). The
  pool use itself was NOT read (no `lv_mem_monitor` in the firmware; instrumentation would need a reflash), so it is not known whether 64 KB
  would have been enough for that calendar (5 objects, 32 events on 30 days); the 32-day worst case above was not played on the board.

## Internal RAM lost at every TLS handshake (fw#85, fixed in `crt_bundle_ekos.c`)

Seen on 2026-12-09 on the desk GT911 board (`apple_calendar` every 5 min, no HTTP server): the free internal RAM read just
before the request fell by about 260 bytes per Wi-Fi wake and never came back: 36 points from 10:45 to 14:00 went from
146 811 to 136 455, least-squares slope -258 B per wake (about -3 KB per hour), no plateau. The guard of the TLS widgets
(`CAL_TLS_INTERNAL_MIN`, 56 000) would have been crossed in about 27 h at 5-minute wakes, in about 12 days at the 1-hour
default. Same slope with `google_calendar` (10-minute and 60-minute wakes, images of 2026-12-06 to 12-08): the loss follows
the number of Wi-Fi wakes, not the time. Timer wakes without Wi-Fi do not lose anything (`MEMP int_free` 131 031 at 8 wakes
and 195 295 at 9 wakes, to the byte, `~/ekos-recovery/lvgl-pool/raw/{A,B}-soak.log`).

- **Cause.** With `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY=y` (needed for `calendar.google.com`, see the TLS
  paragraph above) ESP-IDF 6.0.1 verifies every server certificate through `esp_crt_ca_cb_callback()`
  (`mbedtls/esp_crt_bundle/esp_crt_bundle.c`), which builds a CA candidate for each certificate it finds in the bundle:
  the structure, the name of the subject (`subject_raw.p`) and, for each name of the issuer, the `oid.p` and `val.p`
  buffers, each from its own `calloc`. `mbedtls_x509_crt_free()` frees the structure and the named data of `subject.next`
  (shallow), and `raw.p` only when `own_buffer` is set: `subject_raw.p`, `oid.p` and `val.p` stay lost. 9 blocks of 2 to
  99 bytes (164 bytes of data, about 250 with the heap overhead) per handshake, in internal RAM (`MBEDTLS_INTERNAL_MEM_ALLOC`).
  Every HTTPS request whose chain reaches a certificate of the bundle is concerned (calendars, weather, the other TLS widgets), not only Google's.
- **How it was found.** Temporary image (kept out of the repo, `~/ekos-recovery/heap-leak/` on m2: patch, overlay, logs):
  `heap_caps_get_free_size()` logged at 28 points of the Wi-Fi cycle, and `CONFIG_HEAP_TRACING_STANDALONE` (stack depth 12,
  hash map, 1500 records in PSRAM) from the 3rd to the 5th Wi-Fi stop, listing what is still alive. The Wi-Fi-off level
  (2 s after `clean_stop_wifi()`) read 205 559, 205 311, 205 055 at three consecutive stops (-248, -256); the trace counted 27 internal blocks still alive; the dump
  of the IDF (`heap_trace_dump_caps()`) was cut by the interrupt watchdog after 16 of them (it prints with the interrupts off:
  print the records yourself with `heap_trace_get()` and a delay), all from `esp_crt_copy_asn1` / `esp_crt_ca_cb_callback`
  under `mbedtls_ssl_handshake`, in the sizes 99, 3, 2, 3, 12, 3, 16, 3, 23 bytes, the series twice (one per Wi-Fi cycle; resolve the addresses
  with `xtensa-esp32s3-elf-addr2line -e ekos.elf` on the ELF of the image that ran). The Wi-Fi driver and the netif are balanced to the byte
  (`esp_wifi_init` -56 392 and `esp_wifi_deinit` +56 392; netif create -492 and destroy +492); mDNS, SNTP, DNS and
  `esp_http_client` were not isolated one by one (their steps include the connection state), they are cleared by the trace
  (nothing alive after the fix) and by the constant Wi-Fi-off level.
- **Fix.** `ekos_crt_bundle_attach()` (`components/HTTPS_request/crt_bundle_ekos.c`) calls `esp_crt_bundle_attach()`, reads
  back the callback it installed and replaces it with one that calls it and then moves those buffers into one block that
  the candidate owns (`ekos_crt_own_in_one_block()` in `crt_candidate.c`: `raw.p` with `own_buffer`), which mbedtls frees
  with the candidate. Every `esp_http_client_config_t` of `HTTPS_request` uses it. Without the option it is
  `esp_crt_bundle_attach()` as is. Re-check when ESP-IDF is updated: the wrapper can go if the IDF frees them itself.
- **IDF workaround, to remove when IDF fixes it.** `crt_bundle_ekos.c` replaces behaviour the IDF provides, so it would hide a later
  upstream fix. Validated on ESP-IDF 6.0.1 only: on any other version the build prints `#warning "re-check fw#85: is
  esp_crt_ca_cb_callback() still leaking? if not, remove ekos_crt_bundle_attach()"` (a real warning: the file has
  `-Wno-error=cpp`, the IDF builds with `-Werror`). To tell it is fixed (the host test cannot, it models the structures): build
  without the wrapper (`esp_crt_bundle_attach` back in the `HTTPS_request*.c`) on the new IDF and read the free internal RAM
  with the Wi-Fi off over several consecutive wakes that each make a TLS request: constant to a few bytes (6.0.1: about -250
  per wake), or run the heap trace above and check that no block from `esp_crt_copy_asn1` stays. Then delete `crt_bundle_ekos.c`,
  `crt_candidate.c` and `tests/host`. No upstream Espressif issue or fix for `esp_crt_ca_cb_callback` was found on 2026-12-09
  (GitHub issues and forum searched); not reported by us.
- **Host test** (`sh src/components/HTTPS_request/tests/host/run.sh`, gcc, ASan + UBSan + LeakSanitizer): the candidates built
  as the IDF builds them (6 shapes x 50 rounds) and freed as `mbedtls_x509_crt_free()` frees them, no leak; a parsed
  certificate is not touched; without the fix the same candidates are reported (control), and a no-op and a "no free" mutation
  of the fix fail the test. The host has no mbedtls: the structures are a model (`tests/host/stub/mbedtls/x509_crt.h`); the
  real layout is checked by the build of both variants and by the board.
- **On the board** (GT911, image of the fix, temporary instrumentation as above, 2026-12-09 14:51 to 15:12): the Wi-Fi-off
  level read 205 791 at five consecutive stops (before the fix: -248 and -256 per stop), 201 691 twice with the trace on
  (-4 100 once: its hash map), and the trace listed **no** internal block still alive. Soak on the clean image of the fix (GT911, no instrumentation, 5-minute wakes, same widget configuration as before), 2026-12-09 15:19 to 18:22, 36 wakes: free internal before the request 146 799, then 146 175 .. 145 795 .. 146 175 with no trend (least squares slope **-2.8 bytes per wake** from the third point, -6 from the first; before the fix: -258 over 38 points, then 15 points at about -250), no reset and no panic; free PSRAM flat at 8 092 1xx (slope -1.6 bytes per wake over 3 h, against -240 measured by the trace at three stops), so the lwIP TIME_WAIT blocks do level off.
- **What stays.** Free PSRAM still goes down by about 240 bytes per wake while the wakes follow each other (8 158 348,
  8 158 108, 8 157 876 at three stops): the trace lists the TCP PCB of the closed connection (208 bytes) and the lwIP
  timers it keeps (16 bytes each), all `memp_malloc` of lwIP, in PSRAM (`WiFi/LWIP prefer SPIRAM`). lwIP counts the 120 s
  of TIME_WAIT in its own ticks, which only run while the board is awake (about 10 s per wake), so a PCB stays for about 12
  wakes and then goes: a plateau, not a leak. Not shown on the board for longer than the soak above; it does not touch the
  internal RAM that the TLS guard reads.
- **Not checked.** The standard variant on a board (it builds); a handshake that fails halfway (the candidate is freed by
  mbedtls in the same way); the `malloc` failure of the one block in `ekos_crt_own_in_one_block()` (the candidate then stays
  as the IDF built it, so it leaks as before: not injected).

## Hardening of the HTTP requests (fw#32, fw#33, fw#35)

On `fix/api-hardening` (from `dev` `66c697c`), API 0.10.0, **no contract change**. *host* = host test, *read* = in the code or in
the Xtensa ELF, *seen* = on a board. **Nothing here was seen on a board**: the test is the hostile suite and the protocol in
`~/ekos-recovery/api-hardening/PLAN.md`; replace this paragraph with what they show. Every change turns a request that crashed the
board, or that was accepted by mistake, into a 400 (408 for a stalled body); a success keeps its code, its fields and its route.

- **JSON depth (fw#32).** `json_parse_limited()` (`utils/json_limits.c`) refuses a body with more than `JSON_DEPTH_MAX` = 16 arrays and
  objects open at once, BEFORE `cJSON_Parse()` (400 `Invalid JSON`, the answer of a body that is not JSON; `ota/start` still reads a body that is not JSON as no parameters, an update of unknown size, as it always did, but refuses a deep one). cJSON recurses once per level in parse
  and in delete, whatever `CONFIG_CJSON_NESTING_LIMIT`, on the stack of the HTTP task: 4096 bytes, about 3 KB left at the parse
  (read from `ekos.elf`: `parse_value` + `parse_array`/`parse_object` 64 B per level, `cJSON_Delete` 32 B, the deepest handler
  frame 336 B for `screens/schedule`). 16 levels cost 1 KB: computed, not measured on the board. The deepest real body is 3
  (`PUT /api/ui/widgets`: array, widget, `config`). All ten sites that parse a request body use it (`cfg_auth_mode`, `cfg_auth_token`,
  `cfg_device_info`, `wifi_credentials`, `wifi_switch`, `ota_start`, `widgets`, `scr_active`, `scr_refresh`, `scr_schedule`); the other
  routes refuse a body that is not flat before parsing. A property that must be a string is read with `json_get_string()`
  (NULL unless `cJSON_IsString`): `wifi/credentials` and `wifi/switch` took `valuestring` of a number (NULL) and panicked.
  `unregister_widget()` already had its `lv_obj != NULL` guard on `dev` (fw#67): nothing to do.
- **Bodies (fw#33).** `read_http_request_content(req, &content, max_len)` refuses `Content-Length` above `max_len` (400, before any
  allocation: `HTTP_BODY_MAX_SMALL` 1024 for the Wi-Fi, `ota/start` and `device-info` bodies, `HTTP_BODY_MAX_WIDGETS` 32 KiB for
  `PUT /api/ui/widgets`; 4 widgets as big as the biggest `json_value` are 12.7 KB, `test_body_caps.c` rebuilds them from the limits of
  the widgets). The read (`http_body_read()`, pure) gives up after `HTTP_BODY_TIMEOUTS_MAX` = 3 timeouts in a row (the socket
  timeout is 5 s: 15 s) or `HTTP_BODY_DEADLINE_MS` = 30 s for an incomplete body, and answers 408; a body that arrived is never
  refused for its age. The same bound is in the small readers (`cfg_session`, `cfg_time_format`, `cfg_time`, `cfg_timezone`) and in
  `ota/upload` (timeouts only: one request may carry the whole image). `wifi/credentials` and `wifi/switch` free the body.
- **Values (fw#35).** A screen number is a whole number in `[0, MAX_SCREEN)` (`http_validate.c`), checked before any cast:
  `screen_id` 257, 256, -255, 1.5, 3 and -1 answer 400 on `screens/active` and `screens/refresh`; in `screens/schedule` such
  an entry is skipped (the route always skipped bad entries, so its answer is unchanged). The query `screen=` of `GET screens/layout`
  and `PUT widgets` is 1 to 3 digits below `MAX_SCREEN` (`http_query.c`): `256`, `-254`, `+1`, `0x1`, an empty or non-numeric value, a
  value of 16 characters or more and a query string of 64 bytes or more (the `screen` may be in the cut part) answer 400; no
  `screen`, or another key, still means screen 0. SSID at most 32 bytes and password at most 64 (400, `ssid must be at most 32 bytes`,
  `password must be at most 64 bytes`; empty values and short passwords still pass), hostname at most 31 bytes. Before, a longer
  SSID of `wifi/switch` was cut and connected to another network, and a longer one of `wifi/credentials` was stored and never read back.
  A 32-byte SSID or a 64-byte password now reconnects at boot: `wifi_init_sta()` read the NVS into the 32 and 64 byte arrays of
  `wifi_config_t`, which `nvs_get_str()` refuses (it needs the NUL), and `wifi_switch_task.c` copied with `strcpy()` (1 byte over).
  The routes compare the PATH of `req->uri` (`http_uri_is()`, `http_uri_has_prefix()` in `http_route.c`): `ping?x=1` was 404 and, with
  authentication on, 401. The access table uses the same function, so a query never opens a route that is protected: the three open
  `GET`s only (`test_http_route.c`).
- **Not changed, on purpose.** Errors stay plain text with `Content-Type: text/html` (`httpd_resp_send_err()` of the IDF, about 100
  call sites, the app reads the text): JSON errors would be a contract change. `ota/upload` still has no total deadline.
- **Tests.** `sh src/components/HTTP_server/tests/host/run.sh` (gcc, ASan + UBSan + LSan, no ESP-IDF; the Wi-Fi and screen handlers are the
  firmware files compiled against `tests/host/shim/`) and `sh src/components/ota/tests/host/run.sh`. Against the handlers of
  `dev` 17 of the 28 cases of `test_handlers.c` that apply and 23 checks of `test_screens.c` fail (a crash on a NULL string, an endless wait,
  a leak, 200 on 257 and on a 33-byte SSID).
- **Not covered / not checked.** Everything on a board (stack margin at 16 levels, a client that stalls, the 100-boot series, the standard
  variant); the app side (the repo is not on the build machine: the 400 texts that are new are `screen_id out of range`, `Body too
  large`, `Request body timeout`, `Invalid screen query...`, `ssid/password must be ...`); an allocation failure in the widget list
  (`widget_config_list_create_node` does not test `NULL`), a password under 8 characters or an empty SSID (accepted as before), the
  characters of a hostname, `screen_schedule.c` casting the ids of its own file, `PUT /api/ui/widgets` dropping a widget when the
  queue of 4 stays full.

## Known issues

Several items below (the nesting panics, the non-string Wi-Fi panics, the unfreed bodies, the stalled client, `screen_id` 257, the SSID
length, the query strings) are fixed on `fix/api-hardening`, host-tested and not seen on a board: see "Hardening of the HTTP requests".

Re-tested on 2026-11-06 (evening) directly on `dev` (`fbdab0d` = `df97d4c` + the `lvgl_lock` fix +
the spec merges), ESP-IDF 6.0.1, GT911 variant, both without and with a battery. Items below marked
"(re-confirmed)" were sent to the board again; others are still the `fb1fc76` measurements and are
expected to persist (byte-identical code) but were not re-run.

None of this was re-run after the merge of the 16 MB table, LittleFS and rollback work (`ee18ba0`,
2026-11-13). Reading the diff, the files these items name are untouched, except
`state_init_handler.c` (a log line and the rollback call) and the two widget GET handlers
(`available.c`, `{name}.c`), which now call `read_json_file(path)` without mounting and unmounting
LittleFS around it. Widgets are now restored from LittleFS (`/littlefs/instance`), not from FATFS.

- **`PUT /api/ui/widgets` bypasses authentication entirely** (fixed on `fix/api-auth-methods`, see "HTTP API
  contract": `widgets_put_handler` calls `http_auth_guard()` first; seen on a GT911 board on 2026-12-02: 401 `Missing token`,
  widget list unchanged). `register_widgets()` registers it as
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
  With auth enabled, the open routes matched the spec (`ping`, `device-info` GET, `wifi/scan`,
  `wifi/connect`, `wifi/credentials` POST) plus the `PUT /api/ui/widgets` bypass above;
  `PATCH /config/device-info` was also open in practice because the open-route check matched by URI
  only, not by method (all of it fixed on `fix/api-auth-methods`: per-method table, see "HTTP API contract").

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
- `PUT /api/system/wifi/connect` while already on the stored network sent `200` and then a second
  `500` response on the same connection (measured on `fb1fc76`; since API 0.7.0 it answers `200` once
  and no longer blocks the HTTP task). `POST /api/system/wifi/switch` to an unreachable network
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
    headers, an 8 MB body. `PATCH device-info` with a numeric `device_name` answered 200 (since API 0.7.0
    a `device_name` that is not a string of 1 to 31 bytes answers 400).
  - `wifi/credentials` and `wifi/switch` never free the request body: 20 requests of 20 KB leak
    about 400 KB of PSRAM each, and a few multi-MB bodies take PSRAM from 8.2 MB to 2.1 MB until
    the next reboot.
  - A client that sends `Content-Length: 100` and then stalls blocks the whole HTTP server until
    it closes the socket (`read_http_request_content` loops forever on timeouts).
  - `GET /api/ui/widgets/../screens_schedule.json` serves a file outside the template directory;
    percent-encoded `..` does not work (fixed on `fix/api-auth-methods`: `400` unless the name is a plain
    file name; seen on a GT911 board on 2026-12-02: `..`, `../..`, `..%2f` and `%2e%2e` give 400).
  - `POST /ui/screens/active {"screen_id":257}` is accepted and switches to screen 1 (cast to
    `uint8_t` before the range check); `1.5` is accepted as 1.
  - `POST /wifi/credentials` accepts a 40-character SSID (no length check).
  - `ota/start` with a string `size` is accepted. The "no abort, `ESP_ERR_INVALID_STATE` until the
    next reboot" measured on `fb1fc76` is out of date since `5f64c67`: a failed commit or a stale
    session no longer blocks the next start (see "HTTP smoke test"); the `abort` route and the `error` field of
    `ota/status` came with `feat/ota-failure` (seen on a board, see above).
  - Query strings: `GET /api/system/config/ping?x=1` answers 404, `GET /api/ui/screens?x=1` 501.
- With an empty NVS the board starts in AP mode (`EKOS-Connect-XXXX` and a password of its own since slice 2,
  `192.168.4.1`), `device-info`
  gets defaults derived from the MAC (`device_name` `EKOS-<MAC>`, `serial` `S3-<MAC>`), and
  `PUT /wifi/connect` still answers 200 `connecting`.
- The boot log prints the stored wifi password in clear (`components/wifi/STA_mode.c`; the three lines are
  gone on `fix/api-auth-methods`, the SSID is still printed; the content of the files `write_file_lfs()`
  writes and the values of a `PUT /api/ui/widgets` (`widgets.c`) are no longer printed either).
- `W EPD: epd_wait_flush_complete: TIMEOUT` was seen once, about 6 s after `config/complete`
  following the erase of the last widget on the active screen (not seen in other captures).

Not done around the OTA (state of 2026-11-30): detecting a rollback without a button press; refusing
an OTA under a battery threshold (fw#31); a SHA field in `ota/start` checked by the board (fw#4, board
side); the slot size in `ota/info` (idea, additive); the sensor list in `device-info` (fw#37); a power
cut during an OTA (never tried); the standard (non-GT911) variant ran on a board only for the setup access point tests of 2026-12-01 (OTA never tried on it).
