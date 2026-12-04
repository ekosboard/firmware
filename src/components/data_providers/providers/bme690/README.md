# Bosch BME690 driver

`bme69x.c`, `../../include/providers/bme690/bme69x.h` and `bme69x_defs.h` are the Bosch Sensortec BME690 SensorAPI,
**unmodified** (version 1.1.0, copyright 2025 Bosch Sensortec GmbH, BSD-3-Clause, licence text in each file's header):

- source: https://github.com/boschsensortec/BME690_SensorAPI, commit `8a4d9229aaa26c960ca8f7717cb93087f067ecbe` (2026-02-20)
- sha256: `bme69x.c` c079186889087f97b04bf4a7cbceb9366b1ba6e1fa5a2818a24196717fc46faf,
  `bme69x.h` f8decb821d5bcfd4877e6bfe1e6ff94980055aa6b28aef5a81d8e288cbdb1e60,
  `bme69x_defs.h` 8e0ed7bf0b1f91a5e16012daf99676d1a6ea2d88e6dbd7825be1ae3c45772d49

Why a second driver: the BME690 answers with the same chip id (0x61) as the BME680 and BME688, but it has its own variant id
(register 0xF0 = 0x02) and its own compensation formulas (temperature, pressure and humidity differ from `bme68x.c`). The
`bme68x` driver would start on it and return wrong values.

`bme690_provider.c` is ours: it reads temperature, humidity and pressure in forced mode with the heater off.
