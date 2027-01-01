# ELEGOO H1 HT Custom Firmware

An open-source replacement firmware for the **ELEGOO H1 HT filament dryer**. Get more control over your drying cycles, create custom filament profiles, and monitor temperature and humidity directly from the built-in touchscreen.

**Current release: [Beta 0.21](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases/tag/Beta-0.21)** · December 15, 2026 · [MIT License](LICENSE)

**[Download](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases/tag/Beta-0.20) · [Installation](#installation) · [Features](#features) · [Screenshots](#screenshots) · [Build from source](#build-from-source) · [Community](#community)**

<p align="center">
  <img src="docs/images/home-drying.png" width="480" alt="Home screen during a humidity-controlled PETG-CF drying cycle">
</p>

## Beta 0.21 source changes

- **Two optional experiments** add non-stop drying and continuous spool speeds up to 200% ([#2](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/2)). Both are off by default. See [Experimental features](#experimental-features) for setup and limitations.
- **Fault alerts wake the touchscreen**, even with sound muted. The screen stays on while a fault is active, including when you open the error log from the alert. Once you clear the alert and any pending storage error is resolved, the full screen timeout starts again.
- **P03 thermostat monitoring** retains the heater's warm-up and peak temperature across brief interruptions and automatic lid resumes ([#3](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/3)).
- **Chamber sensor recovery** checks sensor status again after failed reads, failed measurement commands and invalid samples. The firmware repeats setup when needed ([#4](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/4)).

## What's new in Beta 0.20

- **Up to 96 hours of drying** — quick presets for 8, 24, 48, 72 and 96 hours, adjustable in 30-minute increments.
- **Extended humidity-controlled drying** — longer maximum durations and hold times, including custom profiles.
- **Experimental precision thermostat** — tapers heater output near the target temperature using both temperature sensors. Disabled by default.
- **Improved power-loss recovery** — fixes checkpoint handling during continuous spool rotation and preserves compatibility with older time records ([#2](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/2), [#8](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/8)).

[Full release notes and downloads](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases/tag/Beta-0.20) · [All releases](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases)

## Features

| Feature | Description |
| --- | --- |
| Timed drying | Set a drying duration from 30 minutes to 96 hours. |
| Humidity-controlled drying | Set a humidity target, hold time and maximum duration. |
| Custom filament profiles | Save and reuse your own drying programs. |
| Live drying graphs | Monitor chamber temperature, heater temperature and relative humidity. |
| Power-loss recovery | Resume a saved drying cycle after a restart. |
| Start on power-on | Select a startup program or continue the last program; disabled by default. |
| Spool rotation | Off, continuous or interval rotation, with adjustable speed in continuous mode. |
| Fan control | Manually adjust fan speed. |
| Touchscreen settings | Configure lid detection, sounds, screen timeout and theme. |
| Diagnostics | Live sensor readings, component tests and a persistent error log. |
| Manual control | Turn the spool forward or in reverse at a chosen speed, and open or close each vent, while no cycle is active. |
| Experimental UART | Stream temperature, humidity and dryer status to an external serial terminal. |

<details>
<summary><strong>How drying modes, profiles and recovery work</strong></summary>

### Humidity-controlled drying

Set a target relative humidity, maximum duration and **Time near goal**. For example, a target of 20% RH with a two-hour hold ends drying after two continuous hours at 22% RH or lower.

A reading above that range, an interruption or a restart resets the hold timer. **No early stop** runs until the maximum duration. Existing profiles retain their humidity targets and maximum durations after an upgrade; set **Time near goal** to enable early stopping.

With lid detection enabled, opening the lid pauses drying and closing it resumes the remaining time.

### Profiles and cycle editing

Selecting a built-in or saved filament profile returns you to Home. The built-in programs retain their eight-hour defaults for compatibility with saved cycles. Check the spool manufacturer's instructions before starting. Some defaults differ from [ELEGOO's drying guide](https://wiki.elegoo.com/en/tips/fdm-filament-drying-and-storage-guide).

| Material | Built-in program | ELEGOO guidance |
| --- | --- | --- |
| PLA | 55 °C for 8 h | 50–60 °C for 6 h |
| PETG | 65 °C for 8 h | 55–65 °C for 8–10 h |
| ABS | 70 °C for 8 h | 65–75 °C for 4–6 h |
| ASA | 80 °C for 8 h | 65–75 °C for 4–8 h |
| PAHT-CF | 80 °C for 8 h | [ELEGOO PAHT-CF](https://www.elegoo.com/products/paht-cf-filament-1-75mm-colored-1kg) specifies 85 °C for 8 h |

Temperature and time changes are saved automatically. To save a named program, go to **Filament → My profiles → Save current as preset**.

Pause an active cycle to edit its options, including the manual fan. Changing the total duration accounts for the time already spent drying.

### Faults and alarms

- **P02** monitors both valid temperature readings above 100 °C in all phases, including idle and experimental mode. Switch off and unplug the dryer. The alarm repeats at full volume until acknowledged. Acknowledging silences the alarm while the temperature remains high. Starting remains blocked.
- **V01 / V02** can appear after Stop while the vents close. A persistent fault blocks both manual and automatic starts. After resolving the obstruction, use the vent test in Diagnostics to check movement again.
- **T01** includes subzero heater readings and two experimental checks during drying. The firmware counts observed heater-on time. It pauses if the heater stays at least 15 °C below both raw and filtered chamber readings for 30 seconds, or fails to rise by 2 °C in three minutes while at least 5 °C below target. These thresholds still need physical validation.

### Startup and recovery

**Settings → Start on power-on** offers a startup preset or **Continue last program**. The latter resumes an interrupted cycle or repeats the last run. Automatic startup is off by default, requires a closed lid and valid sensor readings, and shows a ten-second countdown with a Cancel button. A manually paused or fault-paused cycle requires a manual start.

### Graphs and rotation

The latest graph is accessible on the finish screen and under **Home → Graph**. Pausing and resuming preserves measurements; starting a fresh cycle or powering off clears the graph stored in RAM.

**Options → Spool rotation** offers continuous rotation at 50%, 75% or 100% speed by default, or interval rotation with one to five one-minute runs per ten minutes. A secure-filament reminder is also available.

</details>

### Manual control

Open **Settings → Diagnostics → Manual control**, available only when no cycle is active. It lists **Fan**, **Spool motor** and **Vents** with their current state; each opens its own page. The fan, spool and vents keep their state while you move between these pages.

- **Fan:** On or Off, with the measured speed in RPM from the fan's tachometer and a speed slider from 10% to 100% PWM (90%, the normal drying duty, by default). The fan stops if it reports no rotation for 3 seconds, which can happen at very low speeds.
- **Spool motor:** Reverse, Stop or Forward, with the lid sensor state shown because lid detection is bypassed, and with a speed slider from 50% to 100% (up to 200% if the experiment is on). Here the spool turns without the fan.
- **Vents:** Open or Close the back or bottom vent. Each vent shows its closed-position switch and motor drive direction. The firmware's usual position check and retries apply. Tap the same button again to retry after a failure. The back vent is the firmware's exhaust channel and the bottom vent its inlet channel, confirmed with Manual control on a physical dryer.
- The fan and spool stop after 10 minutes. The heater stays off. As with the component tests, lid detection is bypassed, so keep clear of the spool. Leaving Manual control stops the fan and spool and closes both vents with a full cycle stop. **Known issue:** that stop also clears an armed **Non-stop drying** run, without notice, so enable it again before pressing Start.

Manual control, including reverse rotation, has been checked on a physical dryer.

### Theme

**Settings → Display → Theme** picks one of four colour themes. The change applies at once and is kept across restarts.

- **Default**: blue-grey with a teal accent.
- **Amber**: a warm sodium street-lamp yellow on dark warm grey.
- **Jade**: a green accent on dark green-grey.
- **Paper**: a light theme in black and grey. Colour is kept only for hot and cold: the heater and humidity badges, the graph and Stop.

Older firmware ignores the setting and shows the default look.

### Experimental features

Open **Settings → Experimental** and scroll down. The following two switches are new in Beta 0.21.

- **Spool speed up to 200%** unlocks 125%, 150%, 175% and 200% under **Options → Spool rotation → Continuous**. Pause an active cycle before changing speed. The dryer remembers the selection. Switching the experiment off brings higher speeds back to 100%. Interval rotation and diagnostics keep their normal speed.
- **Non-stop drying** applies to one manually started run. Enable it before starting, then confirm **Start non-stop drying?** on the touchscreen. It ignores the profile's time and humidity stop conditions for this run. Home shows elapsed drying time in hours and minutes. Pausing freezes the clock. Stop or restart clears the mode and preserves the profile. An interrupted non-stop run blocks automatic startup and requires a fresh manual start. It does not replace the last timed or humidity program. **Known issue:** opening and leaving **Manual control**, or running a component test, clears an armed non-stop run without notice; check the setting again before pressing Start.

Supervise these experiments. Long runs and higher speeds with a loaded spool have not been verified on a physical dryer.

<details>
<summary><strong>Other experiments</strong></summary>

- **Precision thermostat:** uses both heater and chamber temperature measurements and reduces heating pulses near the setpoint. At 55°C, the intended band is 53–57°C after warm-up; this has not yet been validated on physical hardware.
- **UART telemetry:** see the [UART documentation](docs/uart-experiment.md) for wiring, serial settings and telemetry fields.
- **Extended temperature settings:** experimental temperature limits differ from the factory settings and have not been fully validated. Use the standard temperature limit for normal operation.

Experimental features are not a substitute for hardware safety protections.

</details>

## Screenshots

<p align="center">
  <img src="docs/images/profile.png" width="320" alt="Custom filament profiles">
  <img src="docs/images/humidity-drying.png" width="320" alt="Humidity-controlled drying settings">
  <br>
  <img src="docs/images/drying-graph.png" width="320" alt="Temperature and humidity graph">
  <img src="docs/images/diagnostics.png" width="320" alt="Live diagnostics and component tests">
  <br>
  <sub>Beta 0.19 touchscreen previews with example readings.</sub>
</p>

[Browse all screenshots](docs/images/)

> [!CAUTION]
> **Experimental maximum temperature override:** Increasing the maximum drying temperature beyond the factory limit may cause overheating, permanent hardware damage or render the dryer unusable (brick it). The internal bimetal thermal protection may temporarily cut power if it trips. Do not rely on this protection to prevent damage. This feature is not fully validated; keep the factory temperature limit for normal operation.

## Installation

### Compatibility

| Component | Requirement |
| --- | --- |
| Dryer | ELEGOO H1 HT |
| Mainboard | SPA001-MB V1.2 |
| Microcontroller | GD32F303VET6 |
| Factory firmware preparation | ELEGOO v1.2.5 |
| Update media | FAT32-formatted microSD card |

> [!WARNING]
> This is unofficial beta firmware. Physical validation of heating, fault handling, recovery and long-duration operation is ongoing. Unplug the dryer before opening its bottom cover, supervise test cycles, and keep a copy of the factory firmware.

### 1. Prepare the dryer

1. Download the [official ELEGOO v1.2.5 firmware ZIP](https://wiki.elegoo.com/h1-ht/h1_ht_dryer_mcu_elegoo_spa001__v1.2.5.zip).
2. Prepare a FAT32 microSD card using the files from the ZIP and follow the [official firmware update guide](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide).
3. Confirm **Settings → About** shows v1.2.5 before installing custom firmware for the first time.

### 2. Install the custom firmware

1. Download **ELEGOO_H1_HT_Beta_0.20.zip** from the [Beta 0.20 release](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases/tag/Beta-0.20).
2. Extract `ELEGOO_DryerBox.bin` to the root of an empty FAT32 microSD card. No other file is required for the custom update.
3. Follow the same [ELEGOO update procedure](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide).
4. After restarting, verify **Settings → About → Beta 0.20**.

Prefer to compile it yourself? See [Build from source](#build-from-source).

<details>
<summary><strong>Return to factory firmware</strong></summary>

Download the [official v1.2.5 firmware ZIP](https://wiki.elegoo.com/h1-ht/h1_ht_dryer_mcu_elegoo_spa001__v1.2.5.zip), prepare a microSD card with the files from that ZIP, and follow [ELEGOO's firmware update guide](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide).

</details>

## Build from source

The firmware is written in C++17 and uses LVGL 8.3.11.

On Linux or WSL, install Git, GNU Make, GNU binutils, Python 3 and a C++17 compiler. Device builds additionally require the `arm-none-eabi` GCC toolchain and newlib with `libc_nano`.

Run from the repository root:

```sh
git clone --depth 1 --branch v8.3.11 https://github.com/lvgl/lvgl.git lvgl
cd firmware
make test
make preview
make package
```

| Command | Purpose |
| --- | --- |
| `make test` | Run host cycle and journal tests. |
| `make preview` | Run the LVGL interface on the host and generate PPM screenshots. |
| `make package` | Build and package the microSD firmware update. |

The build produces `firmware/build/ELEGOO_H1_HT_Beta_0.21.zip`.

<details>
<summary><strong>Advanced build options and hardware compatibility</strong></summary>

Set `LVGL_DIR` if LVGL is installed elsewhere, or `NEWLIB_SYSROOT` if newlib is installed in a separate sysroot.

Standard builds detect the touchscreen controller at startup. For a known 7-bit I²C address, use:

```sh
make package TOUCH_I2C_ADDRESS=0x15
```

Supported addresses: `0x15`, `0x38`, `0x5a` and `0x5d`. Fixed-address packages are written to `build/touch-<address>/`.

The LCD driver reads the panel ID at startup and supports ST7796, ILI9488 and the factory initialization sequence for ID `0x00FF`. Unknown IDs fall back to ST7796.

Since Beta 0.19, the touchscreen and chamber sensor use GPIO-driven I²C following a report of an unresponsive touchscreen in Beta 0.18. The driver recovers a stuck bus and reports failed transactions if a STOP condition cannot be completed.

</details>

## Testing and development status

| Verification | Beta 0.21 status |
| --- | --- |
| ARM build and package checks | Passed |
| Host cycle and journal tests | Passed |
| LVGL touchscreen tests | Passed |
| Cortex-M4 register emulation | Passed |
| On-device fault handling and backlight tests | Pending |
| Physical spool tests above 100% | Pending |
| Physical long-duration test | Pending |
| Physical thermostat accuracy measurements | Pending |

Automated tests cover simulated 96-hour drying, 30-second recovery checkpoints, long humidity holds, legacy time records and motor stop/restart around flash erase operations. Non-stop tests span 51 simulated days, including millisecond clock rollover. The emulator checks motor pulse timing up to 200%. These tests do not establish physical safety or temperature accuracy.

<details>
<summary><strong>Run hardware emulation tests</strong></summary>

With Unicorn 2.1.4 installed, run from `firmware/`:

```sh
python3 hardware_test.py build/h1ht-beta-0.21.bin
```

For fixed-address builds, pass the corresponding binary and the same address using `--touch-i2c-address`.

</details>

## Documentation

- [Release notes and downloads](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/releases)
- [Touchscreen screenshots](docs/images/)
- [UART telemetry documentation](docs/uart-experiment.md)
- [Beta 0.18 notes and checksum](docs/beta-0.18.md) · [Archived Beta 0.18 ZIP](downloads/ELEGOO_H1_HT_Beta_0.18.zip) (unstable)
- [Beta 0.17 notes](docs/beta-0.17.md)

## Community

If you find this firmware useful, consider **starring the repository**. To receive release notifications, select **Watch → Custom → Releases**.

- [Request a feature](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/new?title=Feature%20request%3A%20)
- [Report a bug or share feedback](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues) — include the firmware version, steps to reproduce and any relevant photos or error codes.
- [Contribute via pull requests](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/pulls) — firmware, UI, tests and documentation improvements are welcome. For larger changes, open an issue first.

## License

The project source is released under the [MIT License](LICENSE). This is an independent community project and is not official ELEGOO firmware.
