# ELEGOO H1 HT Custom Firmware

Full replacement firmware for the **ELEGOO H1 HT filament dryer**. Run the dryer from its built-in touchscreen, save a program for each filament, and see how temperature and humidity change during a cycle.

**[Install the firmware](#install) · [Explore the features](#what-you-can-do) · [Build from source](#build-from-source) · [Join the community](#join-the-community)**

<p align="center">
  <img src="docs/images/home-drying.png" width="480" alt="Beta 0.19 Home during a PETG-CF drying cycle with humidity control">
</p>

## What you can do

Beta 0.20 adds drying times from 30 minutes to 96 hours. Tap the duration in **Time** to choose 8, 24, 48, 72 or 96 hours, then adjust in 30-minute steps. The same picker sets the maximum run time for humidity drying. **Settings → Experimental → Precision thermostat** tapers heater output near the setpoint. It is off by default. The intended band at 55 °C is 53–57 °C after warm-up, pending measurement on the dryer.

Beta 0.19 uses GPIO-driven I²C for the touchscreen and chamber sensor following a report of an unresponsive touchscreen in Beta 0.18.

- **Dry by time or humidity.** In humidity mode, set a target and a maximum run time, then choose **Time near goal** in 30-minute steps. For a target of 20% RH and a hold time of two hours, drying ends early after two continuous hours at 22% RH or lower. A reading above that range, an interruption or a restart resets the humidity timer. **No early stop** runs until the maximum duration. With lid detection enabled, opening the lid pauses drying and closing it resumes the remaining time. After upgrading, existing profiles keep their humidity target and maximum duration. Set **Time near goal** to enable early stop.
- **Save your filament settings.** **Temperature** and **Time** save changes automatically. Open **Filament → My profiles → Save current as preset** to name and keep that program. Pause a drying cycle to edit its options, including the manual fan. Changing the total time counts the time already spent drying.
- **Start drying at power-on.** In **Settings → Start on power-on**, choose a startup preset to run from the beginning, or **Continue last program** to resume an interrupted cycle or repeat your last run. The dryer shows the program name and a ten-second countdown with a **Cancel** button. Automatic startup is off by default and waits for a closed lid and valid sensor readings. A saved cycle that was paused manually or by a fault requires a manual start.
- **See how a cycle is going.** Track chamber temperature, heater temperature and relative humidity during the active cycle. Its graph stays available on the finish screen and Home until the next fresh start or power-off. A saved cycle can be resumed from the touchscreen after a restart.
- **Control the dryer from the touchscreen.** Under **Options → Spool rotation**, choose **Off**, **Continuous** at 50%, 75% or 100% speed, or **Interval** with one to five one-minute runs per ten minutes. The same page has **Secure filament reminder**. Set manual fan speed under **Options** and lid detection, screen timeout and sounds under **Settings**.
- **Temporarily unlock a higher drying temperature.** Under **Settings → Experimental → Maximum drying temperature**, unlock up to 100 °C. P02 is suppressed while unlocked, and heating switches off when either temperature sensor reaches 100 °C. Restarting restores the 85 °C limit and P02.
- **Troubleshoot on the device.** Check live sensor readings, run component tests and review a persistent error log.

<p align="center">
  <img src="docs/images/profile.png" width="320" alt="Two-column view of saved filament profiles with a checkmark on the selected profile">
  <img src="docs/images/humidity-drying.png" width="320" alt="Humidity drying settings with a six-hour maximum, a 20% RH target and a two-hour hold">
  <br>
  <img src="docs/images/drying-graph.png" width="320" alt="Drying graph with separate traces for chamber temperature, heater temperature and relative humidity">
  <img src="docs/images/diagnostics.png" width="320" alt="Live sensor readings and controls for the full self-test and individual component tests">
  <br><sub>Beta 0.19 touchscreen previews with example readings.</sub>
</p>

[Browse Beta 0.19 screenshots](docs/images/) · [Beta 0.18 notes](docs/beta-0.18.md) · [Beta 0.17 notes](docs/beta-0.17.md)

**Experimental UART** streams temperature, humidity and dryer status to a serial terminal. Enable it under **Settings → Experimental → UART**, confirm the restart and connect at **9600 baud, 8N1**. [Wiring, telemetry fields and messages](docs/uart-experiment.md)

## Install

**Supported hardware** · ELEGOO H1 HT with mainboard **SPA001-MB V1.2** and microcontroller **GD32F303VET6**.

The firmware is in beta. Physical validation of heating, fault handling and recovery is ongoing.

1. First update the dryer to the official firmware **v1.2.5**. Download the [official v1.2.5 firmware ZIP](https://wiki.elegoo.com/h1-ht/h1_ht_dryer_mcu_elegoo_spa001__v1.2.5.zip), prepare a FAT32 microSD card with the files from the ZIP, then follow [ELEGOO’s firmware update guide](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide). Unplug the dryer before opening the bottom cover.
2. After the official update, check **Settings → About** and confirm the firmware version is **v1.2.5** before continuing.
3. For Beta 0.20, [build the microSD update ZIP from source](#build-from-source). The repository also contains the [Beta 0.18 update ZIP](downloads/ELEGOO_H1_HT_Beta_0.18.zip). [Beta 0.18 notes and checksum](docs/beta-0.18.md)
4. Extract `ELEGOO_DryerBox.bin` from the custom ZIP to the root of an empty FAT32 microSD card. This is the only file needed for the custom update. Follow the same update guide to install it.
5. After restarting, check that **Settings → About** shows the beta version you installed. To turn the spool throughout drying, select **Options → Spool rotation → Continuous** before starting. Stay with the dryer during your first test cycle.

### Return to factory firmware

Keep a copy of the [official v1.2.5 firmware ZIP](https://wiki.elegoo.com/h1-ht/h1_ht_dryer_mcu_elegoo_spa001__v1.2.5.zip). To return to the factory firmware, prepare the card with the files from that ZIP and follow [ELEGOO’s firmware update guide](https://wiki.elegoo.com/en/filament-dryer/h1-ht/firmware-update-guide).

## Join the community

**Give the repo a ⭐** if you use the firmware or want to follow the project. To get notified about new builds, use **Watch → Custom → Releases**.

- **Request a feature.** Tell us what you want to do on the dryer and when it would help. [Open a feature request](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues/new?title=Feature%20request%3A%20)
- **Share your experience or report a bug.** Tell us which firmware version you used, what you tried and what happened. A photo or an error code helps when you have one. [Browse issues](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/issues)
- **Contribute a change.** Pull requests for firmware fixes, touchscreen improvements, tests and documentation are welcome. For larger changes, open an issue so we can discuss the approach. [Pull requests](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware/pulls)

## Development and license

The firmware is written in C++17 and uses LVGL 8.3.11. It includes host tests for cycle logic and settings, a touchscreen preview, and register-level emulation for the ARM firmware.

The project source is MIT-licensed. [MIT License](LICENSE)

### Build from source

On Linux or WSL, install GNU Make, Git, GNU binutils, Python 3 and a C++17 compiler. For the device build, install the `arm-none-eabi` GCC toolchain and newlib with `libc_nano`.

Run these commands from the repository root.

```sh
git clone --depth 1 --branch v8.3.11 https://github.com/lvgl/lvgl.git lvgl
cd firmware
make test
make preview
make package
```

The update package is written to `firmware/build/ELEGOO_H1_HT_Beta_0.20.zip`. `make test` runs the cycle and journal tests and only needs the host tools. `make preview` runs the LVGL interface on the host and writes PPM screenshots to `firmware/build/`.

Set `LVGL_DIR` on the Make command line if LVGL is installed elsewhere. Use `NEWLIB_SYSROOT` if your newlib headers and libraries are installed in a separate sysroot.

If you know the touchscreen's 7-bit I²C address, build with `make package TOUCH_I2C_ADDRESS=0x15`, substituting your board's address. The supported addresses are `0x15`, `0x38`, `0x5a` and `0x5d`. The firmware uses that controller directly after reset, and the package goes in `build/touch-<address>/`. Standard builds detect the controller at startup.

The LCD driver reads the panel ID over the parallel bus at startup. It supports ST7796, ILI9488 and the factory initialization sequence for ID `0x00FF`. If the ID is unrecognized, the driver uses the ST7796 sequence. The GPIO I²C driver recovers a stuck bus and reports a failed transaction if the bus cannot complete its STOP condition.

With Unicorn 2.1.4 installed, run the register tests from `firmware/`.

```sh
python3 hardware_test.py build/h1ht-beta-0.20.bin
```

For a fixed-address build, pass its binary and the same address with `--touch-i2c-address`.

Beta 0.20 passed the ARM build and package checks, host cycle and journal tests, LVGL touchscreen tests and Cortex-M4 register emulation. Tests cover a simulated 96-hour cycle with recovery checkpoints, long humidity holds, legacy records and motor stop/restart around a flash erase. Physical validation of the temperature band and long-duration operation is pending.
