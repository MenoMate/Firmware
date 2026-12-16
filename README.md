# MenoMate wearable firmware

The MenoMate wearable uses an ESP32-C3 SuperMini and a dual-channel DRV8833 carrier. The firmware reads the NTC, regulates heat, drives patterned vibration, and exposes user controls and status over BLE.

| Reference | Contents |
| --- | --- |
| [Firmware handoff](docs/firmware-handoff.md) | Controller history, current heat and motor behavior, BLE commissioning, findings and next steps |
| [Hardware handoff](docs/hardware-handoff.md) | Parts, point-to-point wiring, chassis design, power and temperature measurements |
| [Current sketch and bench guide](menomate_drv8833_standalone/README.md) | Setup, local passkey provisioning, serial diagnostics and protocol |
| [Software handoff](https://github.com/MenoMate/menomate-mobile/blob/new/docs/software-handoff.md) | Mobile UI, Core, consent, therapy history and demo release |

## Build and operate

1. Use the [standalone sketch](menomate_drv8833_standalone/menomate_drv8833_standalone.ino) with an Arduino ESP32-C3 target and USB CDC enabled for diagnostics. Follow the bench guide to provision the six-digit passkey locally.
2. On power-up the current firmware advertises as **MenoMate-Wearable**. Pair from the mobile app. App and firmware supporting protocol **v7** provide independent Heat and Vibration stops as well as Stop Both.
3. Use the hardware handoff for supply and cutoff checks. The current build has documented battery rail sag and inconsistent combined-load behavior. Verify the power stage and contact surface off-body before relying on the wearable assembly.

`esp32_ble_actuator/`, `menomate_drv8833_bench/` and `bench-build/` preserve earlier commissioning paths. The current application targets `menomate_drv8833_standalone/`.
