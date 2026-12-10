# Minor improvements: plan

**Status.** Written against Beta 0.19. Beta 0.20 implements items 2, 7 and 8. For item 9 it supports up to 96 hours with quick choices and 30-minute adjustments. The custom humidity hold uses a spare option bit so it can reach 95 h 30 min. The sections below preserve the original proposals. For automatic humidity-triggered runs, see [AUTO_MAINTAIN.md](AUTO_MAINTAIN.md).

## Summary

| # | Item | Kind | Effort | Priority |
| --- | --- | --- | --- | --- |
| 1 | Swap a spool without stopping | Feature | Medium | High |
| 2 | Keep recovery checkpoints during continuous rotation | Bug | Small–medium | High |
| 3 | Flash erase timeout shorter than the datasheet maximum | Bug | Small | High |
| 4 | Build check for the 256 KB zero-wait code area | Safeguard | Small | Medium |
| 5 | Longer watchdog timeout | Safeguard | Small | Medium |
| 6 | Checkpoint space check asks for a full record | Bug | Small | Low |
| 7 | Keep the drying graph after a cycle ends | Feature | Small | Low |
| 8 | Decouple old-record decoding from the time limit | Refactor | Small | Low; required before 9 |
| 9 | Raise the maximum drying time to 72 h | Feature | Medium; needs 2 and 8 first | High |
| 10 | Measure humidity sensor self-heating | Investigation | Small | Low |

## 1. Swap a spool without stopping

**Today.** Opening the lid during drying pauses the cycle and shows *"Drying is paused. Close the lid to resume automatically."* with only **Stop cycle** ([beta_ui.cpp](../../firmware/beta_ui.cpp), `Page::lid`). The program cannot be changed from there: `Cycle::optionsEditable()` requires a pause without a notice, and a lid pause carries `Notice::lid`. The two workarounds are both poor:

- **Stop, select, Start.** Three screens, a finish chime and the filament reminder; the graph is cleared.
- **Close the lid, Pause, change program, Resume.** The new spool inherits the old spool's elapsed time, because `adjustPausedProgram` keeps `elapsedAtPauseMs_`. A swapped spool should get a fresh timer.

**Proposed flow.**

1. The lid opens during drying. The lid page shows three buttons:
   - **New spool, same program.** Restarts the timer for the current program.
   - **New spool, change program.** Opens the profile list (built-in and **My profiles**) in a pick mode, like the existing power-on profile chooser (`choosingPowerOn_`). Selecting a profile returns to the lid page.
   - **Stop cycle.** Unchanged.
2. After a choice, the lid page reads *"New spool: PETG 65 °C, 8 h. Close the lid to start."* With **Secure filament reminder** on, it adds a line asking the user to secure the filament end. The user can still change the choice or stop.
3. Closing the lid starts the new program through the existing lid-closed start (`StartTrigger::lidClosed`). The chamber is already warm, so drying continues without a cool-down. If the new target is below the chamber temperature, the existing warm-start path opens the vents and holds the heater off until the chamber has cooled.
4. With lid detection off, the same two buttons appear on the paused Home screen.

**Cycle change.** Add `Cycle::newSpool(unsigned profile)`. It is allowed when `phase_ == Phase::paused` and the notice is `none` or `lid`, never during a fault. It:

- selects the profile;
- sets `totalSeconds_` to the program's duration, `remainingMs_` to the full duration, and `elapsedAtPauseMs_` and `effectiveMs_` to 0;
- leaves the phase and notice unchanged, so the existing resume path is the start of the new run.

The humidity early-stop timer already resets in `start()`. Saving after `newSpool` writes the fresh remaining time, so a power loss before the lid closes recovers the new program from its start.

**App change.**

- A new page mode for picking a profile from the lid page.
- Clear `currentHistory_` and play the start sound when a new-spool program starts, as a fresh start does.
- Record nothing in the fault log.

**Tests (`cycle_test.cpp`, `ui_test.cpp`).**

- `newSpool` resets all timers and keeps the lid pause.
- Closing the lid starts the full duration.
- Exposure and the humidity timer start from zero.
- A lower target takes the warm-start path.
- `newSpool` is refused during a fault notice and while running.
- A snapshot taken after `newSpool` recovers the new program.
- Previews of the lid page with each button.

## 2. Keep recovery checkpoints during continuous rotation

**Problem.** The app does not erase the standby journal page while the spool motor turns ([app.cpp](../../firmware/app.cpp), `rotating` checks), because an erase stalls the stepper interrupt. In **Continuous** mode the motor turns for the whole drying phase. Checkpoints stop when the active page has fewer than 80 blank words, between 0 and about 44 minutes after Start, and do not resume until the motor stops. After a power loss later in the cycle, recovery repeats up to the whole cycle. See [HARDWARE.md](../HARDWARE.md), section 5.

**Fix.**

1. When `journal_.needsPreparation()` is true during continuous rotation, request a short motor hold from `Cycle::outputs` (`motor = false`).
2. Once the stepper has stopped, erase the standby page, then release the hold. [stepper.cpp](../../firmware/drivers/hal/stepper.cpp) may need a stopped query for this. Rotation stops for about 1–2 s once per page, about every 54 minutes of drying, and restarts with the existing 650 ms ramp.
3. Additionally, at Start, prepare the standby page before the motor first runs if it is not blank.

**Tests.** A host test of the save scheduling with continuous rotation over 12 h that checks a checkpoint is written at least every 30 s, except during the erase window.

## 3. Flash erase timeout

**Problem.** `waitReady()` in [journal_flash.cpp](../../firmware/journal_flash.cpp) gives up after `coreClockHz() / 10` cycles (100 ms). The GD32F303 datasheet gives a page erase time of 45 ms typical and 800 ms maximum. If an erase runs past 100 ms while the CPU keeps executing, `finish()` locks the controller while it is still busy and reports failure, which brings up the storage error page.

**Fix.** Use separate limits: about 1 s for an erase, and the current value for a word program (215 µs maximum). Feed the watchdog inside the bounded erase wait, or apply item 5 first.

## 4. Build check for the code area

**Problem.** On the GD32F303VET6 only `0x08000000`–`0x0803FFFF` reads with zero wait states. The linker script allows the application to `0x08047000`. The Beta 0.18 image ends at `0x0803F62C`, 2,516 bytes below the boundary. A larger build would place its end in the slower data area with no warning. Timing-sensitive code there could misbehave: software I²C, the software UART and the stepper interrupt.

**Fix.**

- Make the build fail if `.text`, `.rodata` or the `.data` load image ends above `0x08040000`, using a linker `ASSERT` or a Makefile check, with an explicit opt-out.
- If the image outgrows the code area, move rarely used code, such as setup and diagnostics pages, to a section placed above the boundary. Keep fonts and interrupt handlers below it.

## 5. Longer watchdog timeout

**Problem.** `startWatchdog()` in [board.cpp](../../firmware/drivers/board.cpp) uses prescaler ÷32 and reload 1250: about 1.0 s at the nominal 40 kHz. The datasheet gives no tolerance for the 40 kHz oscillator. A worst-case 800 ms page erase that stalls the CPU leaves little margin.

**Fix.** Raise the reload to about 2.5 s (3125 at ÷32; the maximum is 4095). Heater safety does not depend on this timeout, because the output lease in [cold_outputs.cpp](../../firmware/cold_outputs.cpp) switches the heater off 300 ms after the last refresh.

## 6. Checkpoint space check

**Problem.** `Journal::canSaveWithoutErase()` checks for 80 blank words (a full record) even when the next save is a 4-word checkpoint. It reports "no space" up to 19 checkpoints early, which brings item 2 forward.

**Fix.** Check for the size the next save needs. That means a full record if the packed settings differ from the last full record, otherwise a checkpoint. The comparison already exists at the start of `Journal::save`.

## 7. Keep the drying graph after a cycle ends

**Problem.** `showFinished()` and `stop()` clear `currentHistory_`, and the graph button needs `cycleExists()`. A user cannot check the humidity curve of a cycle that just finished.

**Fix.** Keep the history until the next fresh start, and show **Drying graph** on the finished page and on idle Home while a history exists. RAM use is unchanged: one 96-sample buffer.

## 8. Decouple old-record decoding from the time limit

**Problem.** `readLegacy()` in [storage.cpp](../../firmware/storage.cpp) decodes old records with `customTimeMaxMinutes / customTimeStepMinutes` (24 slots). Changing the maximum drying time would silently misdecode those records.

**Fix.** Replace it with a fixed `constexpr unsigned legacyTimeSlots = 24;` and add a test that decodes a legacy record whose duration is not 8 h.

## 9. Raise the maximum drying time to 72 h

**Background.** The 12 h limit (`customTimeMaxMinutes` in [cycle.hpp](../../firmware/cycle.hpp)) matches ELEGOO's published Custom Mode range. No technical constraint requires it.

**Prerequisites.**

- **Item 8.** `readLegacy()` uses the same constant to decode old records.
- **Item 2.** With continuous rotation, recovery checkpoints stop within about 45 minutes of Start. On a 72 h cycle, a power loss could repeat almost three days of drying.

**What already supports 72 h (4,320 min).**

| Area | Limit | 72 h |
| --- | --- | --- |
| Stored drying time: custom, profiles, last program (8 bits × 30 min) | 127.5 h | 144 slots, fits |
| Cycle timers in ms (`remainingMs_`, `effectiveMs_`, `stableHumidityMs_`) and the humidity hold product `holdMinutes * 60 * 1000` | 49.7 days | 259,200,000 ms, fits |
| Journal `totalSeconds` (`maxTimedSeconds`, below the 2^30 flag bit) | 49.7 days | 259,200 s, fits |
| Time display, `duration()` in [beta_ui.cpp](../../firmware/beta_ui.cpp) | `%02u:%02u` | Shows `72:00` |
| Drying graph | 96 points, interval doubles when full | One point per 64 min at 72 h |
| Flash wear | 100,000 cycles | About 40 erases per page per 72 h cycle; not a limit |

**What needs changing.**

1. **Custom hold time field.** `customHumidityHoldMinutes` is stored in 7 bits of `data[1]` (`<< 25`), a maximum of 127 × 30 min = 63.5 h. With a 72 h maximum the hold slider would allow up to 71.5 h, and holds above 63.5 h would be saved wrongly. Profile and last-program holds use 8 bits and fit. Recommended: cap every hold time at 63.5 h in `validProgram()` and in the hold slider range. A longer hold has no practical use, and the record format stays unchanged.
2. **Time slider.** At 30-minute steps the slider would have 144 positions, about 2 px each on screen. Map slider positions to a table instead: 30 min steps to 12 h, 1 h steps to 24 h, then 2 h steps to 72 h, giving 24 + 12 + 24 = 60 positions. Stored values stay multiples of 30 min. `Action::setTime`, `Action::setHumidityHold` in [app.cpp](../../firmware/app.cpp) and `Ui::updateCustom` convert through the table instead of `minutes / customTimeStepMinutes`.
3. **Constant.** Set `customTimeMaxMinutes = 72 * 60` after item 8.
4. **Tests.** Update the tests that use 720 minutes ([cycle_test.cpp](../../firmware/cycle_test.cpp), [ui_test.cpp](../../firmware/ui_test.cpp)). Add tests for:
   - a 72 h custom program and profile, round-tripped through the journal;
   - rejection of 72 h 30 min;
   - the hold cap at 63.5 h;
   - the slider table at each boundary;
   - recovery of a 72 h cycle with about 70 h remaining.
5. **Docs.** [README.md](../../README.md): state the 30 min–72 h range and that it exceeds ELEGOO's published 12 h.

**Consequences to accept.**

- **Downgrade.** Earlier firmware rejects any program over 12 h in `Settings::valid()`. After a downgrade it ignores a settings record that contains one, and falls back to an older record or the defaults.
- **Unattended run time.** The heater, fan and vents run up to six times longer than ELEGOO specifies. The fan's rated life is unknown ([HARDWARE.md](../HARDWARE.md), section 8). Physical validation of long runs is still pending.

## 10. Measure humidity sensor self-heating

**Background.** The chamber sensor is read about every 200 ms. Aosong recommends intervals over one second for the AHT20 to limit self-heating. The firmware already smooths chamber temperature over about 5 s. See [HARDWARE.md](../HARDWARE.md), section 7.

**Plan.** On a device, log chamber temperature and RH via UART at 200 ms and at 1 s sampling under the same conditions. If the 200 ms reading runs warm or dry, move to 1 s. `heatBudget` allows a chamber reading up to 2 s old and marks the sensor invalid after two failed reads in a row. At 1 s sampling a bus error leaves up to about 2 s with no fresh reading, so either widen that window or keep the failure count at two and accept the shorter margin.
