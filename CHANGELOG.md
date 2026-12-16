# Changelog

What changed in each release of the EKOS firmware, written for the people who own a board.

- The section of a version is the text of its GitHub release, and the EKOS app shows its first 900 characters under
  "What's new": keep it short, in English, with plain words (no issue numbers, no file names).
- While working, add the lines to `[Unreleased]`. Before tagging, rename it to `[X.Y.Z] - date` (X.Y.Z is the version
  of `src/CMakeLists.txt`) and add a new empty `[Unreleased]` above it.
- The job `check:version` fails when the section of the tag is missing or empty, so a release cannot go out without notes.
- The version of the HTTP API (`api/openapi.yaml`) is separate; mention it in a line only when it changes.

## [Unreleased]
- Less ghosting: the screen is now cleaned after a number of refreshes of any kind (touch, app, buttons), not only those of the scheduled updates.
- Faster screen updates: the picture is sent to the display in blocks instead of byte by byte, so each refresh and the first screen after power-on are faster.
- Faster wake-up: the board puts the screen picture back in the display memory in blocks instead of byte by byte, so it is ready sooner after a button press or a timer wake.
- Google and Apple calendar widgets: a new "View" setting shows the week as a grid, one column per day (the widget must be at least 480x320; a smaller one keeps the list).
- New widget "JSON value": shows up to four values read from JSON documents on your network or the internet, such as Home Assistant or ESPHome.
- Indoor climate: the same firmware now works on boards with a BME280 sensor and on boards with a BME690 sensor (it finds out which one is there).
- New option in the app: keep your widgets on the screen when you press a button to configure the board. The "Config mode" screen is not drawn; a small gear tells you the board is awake: in the side bar, or in the top right corner of the screen when the side bar is not shown. On a low battery this lasts 10 minutes instead of an hour. Off by default.
- HTTP API 0.8.0: a new setting for the option above (older firmware does not have it, and the app then hides the option).

## [1.0.0] - 2026-12-14

First release for the first EKOS units.
- Widgets: clock, date, indoor climate, weather, OpenWeatherMap, battery, side bar, HTTP button, Apple and Google calendars.
- Setup: guided Wi-Fi setup with a QR code on the screen, recovery when the network is lost, reset with the two buttons.
- Updates: safer over-the-air updates (the board goes back to the previous firmware if the new one does not start), refused on a low battery.
- Battery: level and USB state shown in the app; the board cuts its power when the battery is empty.
- Stability and security: access token checked on every request, fixes for connection and refresh problems.
