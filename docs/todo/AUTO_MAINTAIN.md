# Auto maintain: plan

**Status.** Proposal, not implemented. 

**Goal.** Keep a stored spool dry without user action. While the dryer is idle, a chamber humidity rise above a user threshold starts a short heated run. The run holds a user-chosen temperature for a user-chosen time, pulses the vents to exhaust moist air, then returns to idle. A fixed 30-minute minimum off time separates runs.

## 1. User settings

New page **Settings → Auto maintain**.

| Setting | Range | Step | Proposed default |
| --- | --- | --- | --- |
| Auto maintain | On / Off | | Off |
| Humidity threshold to start | 10–60 % RH | 5 % | 20 % |
| Target temperature | 45–85 °C | 5 °C | 45 °C |
| Drying time at temperature | 30 min – 12 h | 30 min | 2 h |

- The temperature is capped at the regular 85 °C limit. The experimental unlock never applies to automatic runs.
- Fixed in code (not user settings): minimum off time 30 min, trigger debounce 5 min, vent pulse schedule, run cap (section 3).

## 2. Starting a run

All conditions must hold:

| Condition | Reason |
| --- | --- |
| Auto maintain is on and not blocked by a fault (section 5) | |
| Cycle phase is `idle`. Not `recovery`, `paused`, a self-test or a manual cycle | A saved or user cycle takes priority |
| Valid humidity reading at or above the threshold for 5 continuous minutes | Ignores short spikes such as a lid opening |
| At least 30 minutes since the last automatic or manual cycle ended, and since boot | Minimum off time; no immediate start after power-on |
| No touch for 60 s | Does not change pages under someone using the screen |
| Lid closed, watchdog started, sensors valid, no vent fault | Already enforced for non-manual triggers by `Cycle::start` and `Application::start` |

- **Why idle RH is a usable trigger.** Idle readings are taken near room temperature, so they compare consistently with each other. Right after a run the chamber is still warm and reads low RH. That only delays the next start, which is the safe direction.
- **Why the stop is time-based.** Chamber RH drops sharply as the air heats: air at 22 °C and 20 % RH reads about 5.5 % RH at 45 °C with no water removed. A stop on RH would end within minutes; see the humidity-only result in [02-simulation.md](../drying-research/02-simulation.md). The run therefore ends on time at temperature, not on humidity.

## 3. During a run

| Item | Behaviour |
| --- | --- |
| Program | The auto settings as a timed program (no humidity early stop), started with a new `StartTrigger::automatic` |
| Time at temperature | Counts while raw and filtered chamber temperature are at or above target − 2 °C, the existing `chamberWarm` band in `Cycle::update`. Warm-up, lid pauses and dips after a vent pulse do not count |
| Run cap | Drying time + 2 h total. Ends with a time-limit completion if the chamber cannot hold the band, for example at 85 °C in a cold room. The existing 1-hour heat timeout still faults a heater that never warms |
| Vents | Closed during warm-up. Once time at temperature starts, open both vents for 60 s every 10 minutes, then close. Close at the end of the run, as finished cycles already do |
| Fan | As in normal drying |
| Spool rotation | Off. The spool may be feeding a printer |
| Lid | Existing lid pause and resume |
| Sounds | No start or finish sound. Fault sounds unchanged |
| Screen | Home shows **Auto maintain** with time remaining at temperature, and the drying graph works as usual |

Vent pulse arithmetic: 6 openings per hour, so 12 vent movements per hour. A 2-hour run makes about 24. The vent motor's rated life is unknown; see section 8.

## 4. Ending a run

- **Normal end.** Close the vents, record the end time for the off timer and return to `idle` automatically. Do not show the finished page, which waits for a tap.
- **Run cap reached.** Same, plus a fault-log entry so repeated failures to reach temperature are visible.
- **Manual Stop.** Ends the run and switches auto maintain **off**. The user turns it back on from Settings or Home. This prevents a Stop from being followed by an automatic restart 30 minutes later.

## 5. Faults and safety

- Any fault during an automatic run (`Notice` other than `none` or `lid`) blocks auto maintain until the user acknowledges the fault page. Reuse the `powerOnBlocked_` pattern.
- An automatic run is not recoverable after a power loss: `snapshot()` saves no remaining time for it. After restart the trigger is evaluated again, after the 30-minute boot off time.
- Unattended heating is the main risk. Ship the feature off by default and describe it as experimental until physical validation (section 7) is done.

## 6. Code changes

| File | Change |
| --- | --- |
| [firmware/cycle.hpp](../../firmware/cycle.hpp), [firmware/cycle.cpp](../../firmware/cycle.cpp) | `AutoMaintain` settings struct in `Settings` and validation in `Settings::valid()`. `StartTrigger::automatic`. An `automatic_` flag on `Cycle`, a time-at-temperature counter, the run cap, the vent pulse schedule in `outputs()`, rotation forced off, and automatic return to `idle` on finish |
| [firmware/app.cpp](../../firmware/app.cpp) | Trigger evaluation in `Application::update` (debounce, off timer, touch idle, page handling), Stop disables auto maintain, fault blocking, no start or finish sound for automatic runs |
| [firmware/storage.cpp](../../firmware/storage.cpp) | One new payload word. See below |
| [firmware/beta_ui.cpp](../../firmware/beta_ui.cpp) and its header | Settings page with switch and three sliders. Home status for armed, waiting (off timer) and running |
| [firmware/uart.cpp](../../firmware/uart.cpp) | Optional: report the auto state in telemetry |
| [README.md](../../README.md) | Feature description once implemented |

**Storage.** A full record is 80 words, with the payload starting at word 5. The current payload is 74 words, so words 5–78 are used and exactly one word is free.

- Add one payload word with these fields: enable (1 bit), threshold (7 bits), temperature (7 bits) and time ÷ 30 min (8 bits); 9 bits remain spare. This uses the last free word; any later setting needs a larger record.
- Write under a new `configSignature` (`0x48435436`). Read `0x48435435` records with 74 words and auto maintain off, following the existing `previousConfigSignature` / `humidityHoldSettings` pattern.
- Older firmware does not recognise the new signature. After a downgrade it falls back to an older record or the defaults.
- The fault blocking state can share the existing `powerOnBlockedFlag` handling or take a spare bit in the new word.

## 7. Tests

| Level | Coverage |
| --- | --- |
| Host, `cycle_test.cpp` | Debounce, off timer after a run and after boot, no trigger in `recovery`/`paused`/test, time-at-temperature counting with dips, run cap, vent pulse timing, rotation off, Stop disables auto maintain, fault blocks it, no recovery after a power loss |
| Host, storage | Round trip of the new word, loading `0x48435435` records with auto maintain off, rejection of out-of-range values |
| Host, `ui_test.cpp` | Settings page and Home status previews |
| Emulator, `hardware_test.py` | Automatic start with heater, fan and vent outputs, vent pulse sequence, return to idle |
| Device | 24 h or longer with a spool and desiccant and UART logging. Confirm no short cycling, chamber RH trend between runs, vent reliability under pulsing, and heater behaviour at 45 °C and 85 °C |

## 8. Open questions

- Vent motor life under pulsing. The schedule (60 s every 10 min) is a starting point; change it once vent reliability is known.
- Whether to open the vents only when chamber humidity justifies it. That needs an ambient humidity reference the dryer does not have.
- Whether 2 h at 45 °C is a sensible default for maintenance. The drying research covers full drying, not maintenance.
- Whether automatic runs should use the desiccant differently, for example by keeping the vents closed for part of the run.
