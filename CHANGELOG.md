# Changelog

What changed in each release of the EKOS firmware, written for the people who own a board.

- The section of a version is the text of its GitHub release, and the EKOS app shows its first 900 characters under
  "What's new": keep it short, in English, with plain words (no issue numbers, no file names).
- While working, add the lines to `[Unreleased]`. Before tagging, rename it to `[X.Y.Z] - date` (X.Y.Z is the version
  of `src/CMakeLists.txt`) and add a new empty `[Unreleased]` above it.
- The job `check:version` fails when the section of the tag is missing or empty, so a release cannot go out without notes.
- The version of the HTTP API (`api/openapi.yaml`) is separate; mention it in a line only when it changes.

## [Unreleased]

## [1.2.0] - 2026-12-25
- Touch wake-up (boards with a touch screen): wake the board by touching the screen, only in the hours you choose (up to 8 ranges, optional days). Off by default; to turn it on you need the next version of the app. The first touch only wakes it; the next ones work until 30 seconds after the last. Listening costs about 5 mAh per hour of range. HTTP API 0.11.0: a new setting for it.
- New widget: Stock chart (gold and silver prices from Alpha Vantage; you need your own Alpha Vantage API key, set in the widget's settings), in two sizes (300x140 and 400x200): the last price in large type, an arrow up or down, the variation, and a curve of the last 50 prices with hatching under it. When an update fails, the prices already shown stay on the screen; before the first answer the widget says "No data".
- Clock widget: the day and date now come first, above a thin line, with the time below, like the other widgets. A new "Show date" setting (on by default) leaves only the time, centred in the widget.
- Simple date widget: a new look. The day of the week and the day of the month in large bold type with a thin line between them, in two sizes (170x170 and 250x200, chosen from the size of the box), and "--" until the board knows the time. The day of the month still has two digits (03). The widget now shows the right date as soon as it is drawn, not only after the nightly update.
- Battery widget: a battery icon before the percentage, a small size (114x44) that works alone without the side bar, a "Show voltage" setting (on by default), the whole widget in white on black under 15 %, and a refresh every hour between 06:00 and 22:00 instead of once at night.
- Security: the board no longer restarts when it receives a broken or deeply nested request. It answers with an error instead.
- Security: a client that stays connected without finishing its request can no longer block the board for ever, a request that is too big is refused, and the Wi-Fi requests no longer waste memory.
- Security: screen numbers that do not exist (257, 1.5), Wi-Fi names longer than 32 characters and passwords longer than 64 are refused instead of being cut or taken for another value. A Wi-Fi name of exactly 32 characters now reconnects after a restart. A request with a "?" part (for example /ping?x=1) is understood like the same request without it.
- Time without Internet: with the next version of the app, you can give the board the time when it has no route to the Internet, so the clock, the date and the schedules work. The Internet time wins when the board can reach it. HTTP API 0.10.0: a new setting for it (older firmware does not have it, the app then hides it).
- Wi-Fi: after a failed time synchronization, the next ones no longer fail, and a late answer is used.
- Wi-Fi: a board that is open for configuration now joins your network again by itself when the router comes back, instead of staying offline until the session ends.
- Indoor climate: a new "Units" setting shows the temperature in degrees Fahrenheit and the pressure in inHg. Metric stays the default.
- New option, with the next version of the app: show the time as 12-hour (2:05 PM) or 24-hour (14:05) on the whole board: clock, calendars, weather, indoor climate, side bar. 24-hour by default. HTTP API 0.9.0: a new setting for it (older firmware does not have it, the app then hides it).

## [1.1.0] - 2026-12-18
- New option in the app: keep your widgets on the screen when you press a button to configure the board. The "Config mode" screen is not drawn and a small gear shows that the board is awake. Off by default.
- Google and Apple calendar widgets: a new "View" setting shows the week as a grid (widget of at least 480x320).
- New widget "JSON value": shows up to four values read from JSON documents on your network or the internet, such as Home Assistant or ESPHome.
- Indoor climate: one firmware for boards with a BME280 sensor and boards with a BME690 sensor.
- Faster screen: updates and wake-up are quicker, and the screen is cleaned more often, so there is less ghosting.
- HTTP API 0.8.0: a new setting for the silent option (older firmware does not have it, the app then hides it).

## [1.0.0] - 2026-12-14

First release for the first EKOS units.
- Widgets: clock, date, indoor climate, weather, OpenWeatherMap, battery, side bar, HTTP button, Apple and Google calendars.
- Setup: guided Wi-Fi setup with a QR code on the screen, recovery when the network is lost, reset with the two buttons.
- Updates: safer over-the-air updates (the board goes back to the previous firmware if the new one does not start), refused on a low battery.
- Battery: level and USB state shown in the app; the board cuts its power when the battery is empty.
- Stability and security: access token checked on every request, fixes for connection and refresh problems.
