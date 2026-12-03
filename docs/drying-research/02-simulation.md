# Heat, moisture and vent simulation

In the uncalibrated base case, the humidity-only rule stopped after nine minutes with 98.5% of the initial water still in the filament. Six qualified hours with a humidity condition left 29.2%. The eight-hour timer left 22.0%. Use these results to select device experiments. [Test plan](03-test-plan.md)

## Compared strategies

Each strategy uses the same load, heating power and 55 °C chamber target. Heater thermistor control, sensor filtering, fan trials and protection logic are outside the model. [Firmware comparison](01-firmware-comparison.md)

| Mode | Vents | Endpoint |
| --- | --- | --- |
| Timed | Open once and remain open | Eight hours from Start |
| RH | Same as Timed | Five consecutive minutes at measured RH ≤20% after an assumed TH target crossing at minute four, or the eight-hour limit |
| Candidate | Same as Timed | Six qualified hours at 53–57 °C plus a 20-minute window of sufficiently dry air with open vents and qualified temperature, or the eight-hour limit. Qualification takes five consecutive minutes after entering the band. The exposure and humidity windows may overlap. |
| Pulsed | After first opening, two minutes open and eight closed, repeated | Eight hours |

First opening is assumed at minute four. Sensitivity runs use minute one and minute eight as alternatives. The independently assumed heater threshold at minute four sets the earliest RH endpoint to minute nine.

## Model

Three thermal nodes track chamber air and wall, outer windings and core. The virtual heater has ±0.3 °C hysteresis around 55 °C. Water moves from core to outer windings and exchanges with chamber air. Venting removes vapor and sensible heat. Evaporation cools the outer windings and humid inlet air can cause reabsorption.

| Input | Assumption |
| --- | --- |
| Load | 0.25 or 1 kg, split 35% outer and 65% core, initially 4 g water/kg dry filament. Filament heat capacity 1,450 J/(kg·K), plus 100 J/K per zone for the spool. |
| Chamber and airflow | 600 J/K, 0.012 kg dry air at 101.325 kPa, fully mixed. Closed flow 0.000012 kg/s, open flow 0.00040 kg/s by default. |
| Heat transfer | 3 W/K chamber to outer layer, 0.65 W/K outer to core, 1.15 W/K chamber to ambient plus ventilation loss. Electrical demand 105 W when heating plus 4 W continuously. |
| Moisture transport | At 55 °C, 0.32/h internally and 1.70/h at the surface. Each doubles per 10 °C rise in its own zone. Surface equilibrium moisture is four times local RH as a fraction in g/kg. Latent heat is 2,300 J/g. |
| Air measurement | Vapor pressure from temperature and RH. The candidate normalizes measured RH to 55 °C. The result describes chamber air. |

The model uses assumed filament properties and excludes condensation, spool rotation, fan-speed effects, actuator energy and moisture in cardboard. It assumes the vents attain each commanded position. [Vapor pressure equations](https://www.eol.ucar.edu/data-software/conventions-and-standards/water-vapor-pressure-formulations)

## Results

Base uses 1 kg at 20 °C and 50% ambient RH. Light uses 0.25 kg. Humid uses 28 °C and 85% RH. Slow halves internal moisture transport. Water remaining is the combined percentage of initial filament water. Vent changes count commands to both vents as one and omit final closure. The last column compares the same modeled core moisture of 2 g/kg and may extend beyond the virtual stop. This threshold is a comparison point.

| Scenario | Strategy | Stop reason | Stop (min) | Water remaining (%) | Core (g/kg) | Energy to stop (Wh) | Vent changes | At 2 g/kg (min/Wh) |
| --- | --- | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Base | Timed | Timed | 480.0 | 22.0 | 1.07 | 487.0 | 1 | 270.6/282.9 |
| Base | RH | RH | 9.0 | 98.5 | 4.00 | 16.4 | 1 | 270.6/282.9 |
| Base | Candidate | Time + RH | 372.8 | 29.2 | 1.46 | 382.6 | 1 | 270.6/282.9 |
| Base | Pulsed | Timed | 480.0 | 22.8 | 1.10 | 401.5 | 96 | 276.7/240.3 |
| Light | Timed | Timed | 480.0 | 20.5 | 0.99 | 475.5 | 1 | 243.2/245.3 |
| Light | RH | RH | 9.0 | 97.3 | 4.00 | 14.9 | 1 | 243.2/245.3 |
| Light | Candidate | Time + RH | 370.8 | 27.1 | 1.35 | 369.2 | 1 | 243.2/245.3 |
| Light | Pulsed | Timed | 480.0 | 20.5 | 0.99 | 389.9 | 96 | 243.9/202.8 |
| Humid | Timed | Timed | 480.0 | 32.7 | 1.47 | 383.8 | 1 | 322.1/262.7 |
| Humid | RH | Limit | 480.0 | 32.7 | 1.47 | 383.8 | 1 | 322.1/262.7 |
| Humid | Candidate | Limit | 480.0 | 32.7 | 1.47 | 383.8 | 1 | 322.1/262.7 |
| Humid | Pulsed | Timed | 480.0 | 33.2 | 1.49 | 318.6 | 96 | 327.4/222.6 |
| Slow | Timed | Timed | 480.0 | 33.7 | 1.78 | 486.7 | 1 | 418.8/427.1 |
| Slow | RH | RH | 9.0 | 98.5 | 4.00 | 16.4 | 1 | 418.8/427.1 |
| Slow | Candidate | Time + RH | 372.8 | 40.8 | 2.18 | 382.3 | 1 | 418.8/427.1 |
| Slow | Pulsed | Timed | 480.0 | 34.2 | 1.80 | 401.2 | 96 | 424.1/356.7 |

- Base and Slow candidate runs both stop at 372.8 minutes but retain 1.46 and 2.18 g/kg in the core. Minimum exposure needs calibration by product and load.
- First opening at minutes 1, 4 and 8 leaves 21.99%, 21.99% and 21.97% after eight hours, using 487.15, 487.00 and 486.27 Wh.
- Pulsing uses 240.3 Wh at 2 g/kg versus 282.9 Wh continuously open. It adds 6.1 minutes and raises joint vent changes over eight hours from 1 to 96.
- In the Humid case, a synthetic −2 percentage point RH error changes the RH stop from eight hours to 9.7 minutes at 4.00 g/kg. The candidate stops at 369.2 minutes with 1.81 g/kg. With +2 points both time out.
- At constant vapor pressure, air at 20 °C and 50% RH reaches about 7.4% RH when heated to 55 °C. Air at 28 °C and 85% RH remains above 20% before filament releases water. [Humidity and temperature](https://www.vaisala.com/en/application-note/many-faces-of-water-vapor-relative-humidity-dewpoint-mixing-ratio)

### Sensitivity and numerical checks

The 16 deterministic cases combine two loads, two ambient conditions, two open flow rates and two internal transport rates. Both schedules reach 2 g/kg within eight hours in 12 pairs. In those pairs pulsing saves 5.7–24.4% modeled energy at equal core moisture. At least one schedule misses the threshold in the other four. Candidate endpoint core moisture spans 1.01–2.19 g/kg. These ranges describe input sensitivity.

Water balance closes within 0.00000001 g. For the base candidate, the 1-second Euler step gives 372.97 min, 29.18% water remaining and 382.91 Wh. At five seconds it gives 372.83 min, 29.23% and 382.58 Wh.

## Reproduce the simulation

Save the code as `drying_model.py` and run `python drying_model.py` with Python 3.10 or later. It uses the standard library.

```python
from dataclasses import dataclass, replace
from math import exp
from itertools import product

@dataclass(frozen=True)
class Case:
    load: float = 1.0           # kg dry filament
    ambient: float = 20.0       # degrees Celsius
    ambient_rh: float = 0.50    # fraction
    vent_flow: float = 0.00040  # kg dry air per second with vents open
    kinetics: float = 1.0       # internal moisture transport multiplier
    rh_bias: float = 0.0        # RH measurement offset in percentage points

def saturation(t):
    return 0.61121 * exp((18.678 - t / 234.5) * t / (257.14 + t))  # kPa

def mixing_ratio(pv):
    return 621.98 * pv / (101.325 - pv)  # g/kg dry air

def vapor_pressure(w):
    return 101.325 * w / (621.98 + w)

GOAL, CAP, DRY_AIR = 55.0, 8 * 3600, 0.012

def run(case, mode, opening=240, step=5, period=600, opened=120):
    air = shell = core = case.ambient
    outer_mass, inner_mass = case.load * 0.35, case.load * 0.65
    outer_water, inner_water = 4 * outer_mass, 4 * inner_mass  # g water
    inlet = mixing_ratio(case.ambient_rh * saturation(air))
    w = inlet
    heat = vent = False
    moves = eligible = exposure = rh_time = finish_window = 0
    joules = out_water = 0.0
    at_reference = None
    stop = None
    for now in range(step, CAP + 1, step):
        begin = now - step
        requested = begin >= opening
        if mode == "Pulsed" and requested:
            requested = (begin - opening) % period < opened
        moves += int(vent != requested)
        vent = requested
        flow = case.vent_flow if vent else 0.000012
        if air <= GOAL - 0.3:
            heat = True
        elif air >= GOAL + 0.3:
            heat = False
        power = 105.0 * heat
        joules += (power + 4.0) * step

        # Two water stores. Positive flows run from core to outer layer to air.
        pv = vapor_pressure(w)
        surface_rh = pv / saturation(shell)
        assert 0 <= surface_rh <= 1  # condensation is outside the model
        equilibrium = 4.0 * surface_rh  # assumed g/kg at the material surface
        outer_x, inner_x = outer_water / outer_mass, inner_water / inner_mass
        internal = (0.32 / 3600) * case.kinetics * 2**((core - GOAL) / 10)
        surface = (1.70 / 3600) * 2**((shell - GOAL) / 10)
        from_core = internal * inner_mass * (inner_x - outer_x)
        evap = surface * outer_mass * (outer_x - equilibrium)
        exhaust = flow * (w - inlet)
        outer_water += (from_core - evap) * step
        inner_water -= from_core * step
        w += (evap - exhaust) * step / DRY_AIR
        out_water += exhaust * step

        # Heat flows in watts. The air node includes the chamber wall.
        to_shell = 3.0 * (air - shell)
        to_core = 0.65 * (shell - core)
        loss = (1.15 + 1005 * flow) * (air - case.ambient)
        air += (power - loss - to_shell) * step / 600
        shell += (to_shell - to_core - 2300 * evap) * step / (1450 * outer_mass + 100)
        core += to_core * step / (1450 * inner_mass + 100)

        pv = vapor_pressure(w)
        rh = 100 * pv / saturation(air)
        assert 0 <= rh <= 100 and inner_water >= 0 and outer_water >= 0
        in_band = abs(air - GOAL) <= 2
        eligible = eligible + step if in_band else 0
        if eligible >= 300:
            exposure += step
        # The heater is assumed to reach its target at 240 s.
        measured_rh = max(0, min(100, rh + case.rh_bias))
        rh_at_goal = measured_rh * saturation(air) / saturation(GOAL)
        rh_time = rh_time + step if begin >= 240 and measured_rh <= 20 else 0
        stable_air = eligible >= 300 and vent and rh_at_goal <= 20
        finish_window = finish_window + step if stable_air else 0
        residual = (outer_water + inner_water) / (4 * case.load)
        core_x = inner_water / inner_mass
        if core_x <= 2 and at_reference is None:
            at_reference = (now / 60, joules / 3600)
        reason = ""
        if mode == "RH" and rh_time >= 300:
            reason = "RH"
        elif mode == "Candidate" and exposure >= 6 * 3600 and finish_window >= 1200:
            reason = "Time + RH"
        elif now == CAP:
            reason = "Limit" if mode in ("RH", "Candidate") else "Timed"
        if reason and stop is None:
            stop = (reason, now / 60, 100 * residual, core_x, joules / 3600, moves)
        # Continue after virtual stop to compare strategies at equal core moisture.
    balance = (outer_water + inner_water + DRY_AIR * (w - inlet)
               + out_water - 4 * case.load)
    assert abs(balance) < 1e-8
    return stop, at_reference

if __name__ == "__main__":
    base = Case()
    for name, case in [("Base", base), ("Light", replace(base, load=0.25)),
                       ("Humid", replace(base, ambient=28, ambient_rh=0.85)),
                       ("Slow", replace(base, kinetics=0.5))]:
        for mode in ("Timed", "RH", "Candidate", "Pulsed"):
            result, ref = run(case, mode)
            reason, minutes, percent, core_x, wh, moves = result
            ref_text = "—" if ref is None else f"{ref[0]:.1f}/{ref[1]:.1f}"
            print(f"| {name} | {mode} | {reason} | {minutes:.1f} | {percent:.1f}"
                  f" | {core_x:.2f} | {wh:.1f} | {moves} | {ref_text} |")
    for minute in (1, 4, 8):
        stop, _ = run(base, "Timed", opening=minute * 60)
        print(f"first opening {minute} min: {stop[2]:.2f}% remaining, {stop[4]:.2f} Wh")
    ratios, forecasts, misses = [], [], 0
    for load, room, flow, diffusion in product((0.25, 1.0), ((20, .5), (28, .85)),
                                              (.00020, .00060), (.5, 1.5)):
        case = Case(load, *room, flow, diffusion)
        _, single = run(case, "Timed")
        _, Pulsee = run(case, "Pulsed")
        candidate, _ = run(case, "Candidate")
        forecasts.append(candidate[3])
        if single is None or Pulsee is None:
            misses += 1
        else:
            ratios.append(100 * (Pulsee[1] / single[1] - 1))
    print(f"Pulsed venting: {len(ratios)} pairs, {misses} without a common endpoint, "
          f"{min(ratios):+.1f}% to {max(ratios):+.1f}% Wh bij 2 g/kg in the core")
    print(f"Candidate: {min(forecasts):.2f} to {max(forecasts):.2f} g/kg in the core")
    for bias in (-2, 0, 2):
        case = replace(base, ambient=28, ambient_rh=.85, rh_bias=bias)
        for mode in ("RH", "Candidate"):
            stop, _ = run(case, mode)
            print(f"offset {bias:+} pp, {mode}: {stop[0]}, {stop[1]:.1f} min, "
                  f"{stop[3]:.2f} g/kg in the core")
    # Additional vent schedules in 04-conclusions.md, all 20% open.
    for period in (300, 600, 1200, 1800):
        stop, ref = run(base, "Pulsed", period=period, opened=period // 5)
        print(f"schedule {period // 300}/{period // 60} min: {ref[0]:.1f} min, "
              f"{ref[1]:.1f} Wh, {stop[5]} changes over 8 hours")
    for seconds in (1, 5):
        stop, _ = run(base, "Candidate", step=seconds)
        print(f"step {seconds} s: {stop[1]:.2f} min, {stop[2]:.2f}% remaining, {stop[4]:.2f} Wh")
```
