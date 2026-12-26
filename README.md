# MenoMate wearable firmware

The MenoMate wearable uses an ESP32-C3 SuperMini and a dual-channel DRV8833 carrier. The firmware reads the NTC, regulates heat, drives patterned vibration, and exposes user controls and status over BLE.

The [current sketch and bench guide](menomate_drv8833_standalone/README.md) covers wiring, local passkey provisioning, serial diagnostics, and the BLE protocol. See the **calibration and cutoff flag warning** at the top of that guide before flashing a new or unverified board.

## Build and operate

1. Use the [standalone sketch](menomate_drv8833_standalone/menomate_drv8833_standalone.ino) with an Arduino ESP32-C3 target and USB CDC enabled for diagnostics. Follow the bench guide to provision the six-digit passkey locally.
2. On power-up the current firmware advertises as **MenoMate-Wearable**. Pair from the mobile app. App and firmware supporting protocol **v7** provide independent Heat and Vibration stops as well as Stop Both.
3. Follow the bench guide for combined-load supply and cutoff checks. Verify the power stage and contact surface off-body before relying on the wearable assembly.

`esp32_ble_actuator/`, `menomate_drv8833_bench/` and `bench-build/` preserve earlier commissioning paths. The current application targets `menomate_drv8833_standalone/`.
