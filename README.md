# EKOS Firmware

> The open-source firmware powering EKOS.  
> A calm, open, and long-lasting connected e-paper display, designed to respect your space and your time.

![EKOS Device](https://ekosboard.com/assets/readme_ks.avif)

EKOS began as a [Kickstarter project](https://www.kickstarter.com/projects/ekosboard/ekos-programmable-open-source-epaper-hub-in-solid-oak).

---

## What is EKOS?

EKOS is an open-source connected e-paper display powered by an ESP32-S3.

It shows essential information without notifications, feeds, or distractions: low power, always visible, and fully under your control. Everything is drawn on the board itself (LVGL), your layouts are stored on it, and no account is needed.

More about the project: https://ekosboard.com

---

## Mobile app

**EKOS Connect** sets up a board and manages its widgets, screens and updates. It is optional: the firmware exposes a local REST API that does the same.

- iOS: [App Store](https://apps.apple.com/app/id6834022737)
- Android: [Google Play](https://play.google.com/store/apps/details?id=com.ekosboard.connect)

---

## About this repository

This repository holds the firmware that runs on EKOS boards. It is responsible for:

- Display rendering (LVGL) and the e-paper refresh
- The widgets and the screen lists
- Wi-Fi provisioning and the local HTTP API
- Storage (LittleFS) and power management
- Over-the-air (OTA) updates with rollback

### Key features

- ESP32-S3 (N16R8: 16 MB flash, 8 MB PSRAM), ESP-IDF 6.0.1
- Modular widgets described by JSON templates (schema 1); adding one means one C file and one template
- Local REST API with Bearer authentication, described by an OpenAPI 3.1 contract ([`api/openapi.yaml`](api/openapi.yaml))
- Optional GT911 capacitive touch; two firmware variants (standard and GT911)
- Sensors on the pogo connector: BME690 (temperature, humidity, pressure, gas) or BME280
- No cloud dependency for your data; widgets reach the internet only for the data they show

### Widgets in the release

Clock, Simple Date, Indoor climate, Weather, OpenWeatherMap, Battery, Side bar, HTTP button, Apple Calendar, Google Calendar, JSON value and Stock chart.
Which ones are built is set in `src/sdkconfig` (`CONFIG_WIDGET_<NAME>=y`).

---

## Quick start

### Install a release

Download `ekos_merge_vX.Y.Z.bin` (or `ekos_merge_vX.Y.Z_gt911.bin` for a board with the GT911 touch panel) from the [releases](https://github.com/ekosboard/firmware/releases) and write it at `0x0`. This is for a **blank board**: it overwrites the whole flash, settings included. The steps are in [Flash the firmware (DIY)](https://docs.ekosboard.com/docs/user-guide/installation). To update a board, use the app (it takes `ekos_ota_vX.Y.Z.bin` from the release) or the `/api/system/ota/*` endpoints.

### Build from source

You need [ESP-IDF 6.0.1](https://docs.espressif.com/projects/esp-idf/en/v6.0.1/esp32s3/get-started/) (the version `src/main/idf_component.yml` asks for). The project is in `src/`; the target is already ESP32-S3.

```bash
git clone https://github.com/ekosboard/firmware.git
cd firmware/src

# Standard board (no touch)
idf.py -B build/std -DSDKCONFIG=build/std/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig" build
idf.py -B build/std -p /dev/ttyUSB0 flash

# Board with the GT911 touch panel
idf.py -B build/gt911 -DSDKCONFIG=build/gt911/sdkconfig -DSDKCONFIG_DEFAULTS="sdkconfig;sdkconfig.gt911" build
idf.py -B build/gt911 -p /dev/ttyUSB0 flash
```

`idf.py flash` writes the bootloader, the partition table and the application; it keeps what is stored on the board (Wi-Fi, widgets, screens). Use one build directory per variant: the `sdkconfig` of a build directory wins over the defaults.

The documentation explains the rest: [architecture](https://docs.ekosboard.com/docs/developer-guide/architecture), [creating a widget](https://docs.ekosboard.com/docs/developer-guide/widgets/create-widget), the [API](https://docs.ekosboard.com/api/) and the [code reference](https://docs.ekosboard.com/code/).

---

## Documentation

> https://docs.ekosboard.com

---

## Hardware

Official hardware files (PCB, enclosure, schematics): https://github.com/ekosboard/hardware

The pogo connector (16 pins) is described in the [hardware reference](https://docs.ekosboard.com/docs/hardware/pogo-connector).

---

## Community

- Discord: https://discord.gg/vARyTqtA6H

Feedback, ideas and contributions are welcome.

---

## Buy a board

Official EKOS devices: https://buy.ekosboard.com

---

## Contributing

Contributions are welcome: fixes, new widgets, improvements. Please open an issue or a pull request, and read the [developer guide](https://docs.ekosboard.com/docs/developer-guide/architecture) first. Any change to the HTTP API starts with `api/openapi.yaml`.

---

## License

This project is licensed under the GNU General Public License v3.0 (GPL-3.0).

You are free to use, modify and distribute this software. If you distribute modified versions, you must also release your changes under GPLv3.

See the `LICENSE` file for full details.
