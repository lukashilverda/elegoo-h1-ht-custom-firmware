# ELEGOO H1 HT beta 0.17

These notes describe the original beta 0.17 release for the SPA001-MB V1.2 board with the GD32F303VET6 MCU. It follows beta 0.16. **Settings → About** identifies this version as **Beta 0.17**. For the current download with UART and continuous spool rotation, see the [beta 0.18 installation instructions](../README.md#install).

## Drying

- Home averages valid heater thermistor (TH) readings over the previous second. During active drying it applies the factory v1.2.5 temperature bands, including the special case exactly 11 °C below target. With a 55 °C target, the display stays at 55 °C while TH fluctuates between 53 and 59 °C. While idle or paused, Home uses the average directly. After the first valid reading, the display changes by at most 1 °C per second. It shows whole degrees in the selected unit and `--` for an invalid reading. [Home screen](screenshots/home-idle.png)
- On Home, choose **Set time → Humidity drying** to set a relative humidity target and maximum duration. Once the heater reaches its setpoint, humidity must stay at or below target for five uninterrupted minutes. An invalid humidity reading, an open lid or a pause interrupts this window. Warm-up counts toward the maximum runtime.
- **Set temp** opens the temperature selector. **Apply** updates the target while keeping the rest of the program. **Set time** opens the full scrollable list of drying settings.
- Under **Filament**, **Built-in presets** and **My profiles** have separate screens. Scroll the two-column list to see each profile's name, temperature and optional humidity target. Tap a card to select it and keep browsing. A checkmark identifies the active profile.
- **Save current profile** stores the selected temperature, duration and optional humidity target. Enter a name to save and activate it. **Edit** lets you modify or delete any of your eight personal profiles. Returning to Options restores your scroll position.
- The 30-minute extension control has been removed. Resuming an older saved cycle preserves its recorded remaining time.
- The default temperature limit is 85 °C. Under **Settings → Experimental → Maximum drying temperature**, a warning precedes the option to raise it to 100 °C. The dryer saves your choice. Restoring the 85 °C limit caps the current setpoint and preserves stored profile values.

## Display, graph and sound

- **Settings → Screen timeout** offers Off, 1, 5, 15 or 30 minutes. The first tap wakes the backlight. A fault keeps the screen awake while its message or log is open.
- **Drying graph** in the chamber view and Diagnostics shows chamber temperature, heater temperature and RH for the current or previous session. It samples every 30 seconds initially and increases the interval for longer sessions. History is held in RAM.
- **Settings → Beeper** saves the volume and preferences for boot, start, stop or completion, and faults. Boot plays two short beeps. The fault signal plays twice. The manual beeper test plays three rising tones and uses 50% volume when normal volume is set to zero.

## Diagnostics and faults

Diagnostics and the detail view opened from the top Home tile update temperatures every 500 ms to one decimal place. Choose **Full self-test** for all components or **Component tests** to test one. Both vents open and close with position feedback. The fan test checks feedback pulses. The spool drive and beeper tests ask for user confirmation. The sensor test checks for valid temperature and humidity readings.

Diagnostics accept an open lid. The supervised heater test requires fan feedback, valid sensor readings and a starting temperature of 40 °C or below. It looks for a rise of at least 3 °C within 15 seconds. Heating stops on success, at 50 °C or at the 15-second limit.

- **P01** checks whether the heater sensor has reached at least the setpoint minus 5 °C within one hour.
- **P03** flags a possible bimetal thermostat interruption if a previously warm heater cools substantially and fails to recover during roughly two minutes of confirmed heater output. The session stops heating. Let the dryer cool, using **Manual fan** if desired, and try again later at a lower temperature.
- **Settings → Error log** stores the last 30 faults and the heater temperature at each fault when available. Fault messages link directly to the log. Flash retains the log and settings across ordinary power cycles.

**Settings → About** credits Lukas Hilverda and includes a QR code for the project. [GitHub repository](https://github.com/lukashilverda/elegoo-h1-ht-custom-firmware) · [Beta 0.17 screenshots](screenshots/)

## Build and verification

For the original beta 0.17 source, run the following from `firmware/` with the matching dependencies. [Build requirements](../README.md#build-from-source)

| Command | Coverage |
| --- | --- |
| `make package` | Device firmware and microSD update, ARM GCC 14.2.1 |
| `make test` | Cycle control and flash recovery, host GCC 15.2.0 |
| `make preview` | LVGL rendering and touchscreen controls |
| `python3 hardware_test.py build/h1ht-beta-0.17.bin` | ARM register model and firmware interaction, Unicorn 2.1.4 |

Host, preview and ARM register tests passed. Home tests cover v1.2.5 band boundaries, averaging, rate limiting, pause, sensor loss and recovery, and Fahrenheit display. The application was 221,352 bytes and the padded update file was 262,692 bytes. Peak LVGL heap use in the screen tests was 8,499 bytes.

| Original beta 0.17 file | SHA-256 |
| --- | --- |
| Update ZIP | `e747a3622d091d60608cb4e70aabe676375e92cdff3b3d81d5584c230c6b370d` |
| `ELEGOO_DryerBox.bin` (the ZIP's only entry) | `c2c0f4f9e3dbf1a9629993a8d752e607de27644bb18ce08832e95da7e6928174` |

Electrical, thermal and mechanical behavior still requires physical testing, including audible volume, vent operation, thermostat detection and drying above 85 °C.
