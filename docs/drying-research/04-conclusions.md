# Drying research conclusions

Use the temperature and time recommended for the specific filament and spool. Factory v1.2.5 and beta 0.17 support timed drying. In beta 0.17, save the recipe as a named timed profile. The built-in PETG preset is 65 °C for eight hours in both versions, whereas Prusament specifies 55 °C for six hours for its PETG. [Firmware comparison](01-firmware-comparison.md) · [Prusa drying guidance](https://help.prusa3d.com/article/drying-filament_332086)

For automatic completion, measure qualified chamber exposure and use stable humidity as a second condition. The air sensor cannot measure water in the inner windings. Calibrate the minimum time for each tested product and load. Beta 0.18 implements the combined condition and shows the stop reason. [Release notes](../beta-0.18.md)

## Vent timing

The following results are from the uncalibrated base simulation. All pulse schedules use 20% open time. The comparison point is 2 g water per kg of dry filament in the simulated core.

| Vent schedule | Minutes to 2 g/kg | Wh to 2 g/kg | Joint vent changes in eight hours |
| --- | ---: | ---: | ---: |
| Open continuously after warm-up | 270.6 | 282.9 | 1 |
| One minute per five minutes | 274.2 | 237.9 | 191 |
| Two minutes per ten minutes | 276.7 | 240.3 | 96 |
| Four minutes per twenty minutes | 281.2 | 243.5 | 48 |
| Six minutes per thirty minutes | 284.7 | 247.1 | 32 |

Keep the continuous opening as the reference. Six minutes per half-hour took about 14 minutes longer and used about 36 Wh less in the model. It required 32 joint changes. The model assumes known airflow and reliable vent movement and excludes actuator energy. Verify energy and wear on the device. [Simulation and code](02-simulation.md)

During a reference timed program, record when the candidate would have stopped while allowing the reference to finish. Sample matched spools at the two endpoints and compare inner and outer moisture. Enable automatic shortening for a product after repeated trials meet the agreed inner-layer limit. Test vent timing separately. [Test plan](03-test-plan.md)
