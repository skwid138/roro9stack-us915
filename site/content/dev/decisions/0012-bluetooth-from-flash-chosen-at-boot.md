+++
title = "Bluetooth runs its controller from flash, is chosen at boot, and the firmware makes room for it"
description = "M6 has the official MeshCore app drive the device over Bluetooth Low Energy. Linked as it comes, Bluetooth cost 27 KB of free heap and crashed the device when it started. The controller now runs from flash, is chosen at boot, and the firmware made room for it."
weight = 12

[extra]
docs = true
source = "docs/adr/0012-bluetooth-from-flash-chosen-at-boot.md"
tag = "ADR 0012"
+++
M6 has the official MeshCore app drive the device over Bluetooth Low Energy. The rebuilt framework (ADR 0006) already has NimBLE, ESP-IDF's BLE host, and Arduino's BLE library on top of it. Linked as it comes, it didn't fit (M6 step 1, 2026-11-12):

- **It cost about 27 KB of free heap without ever being started.** On the ESP32-S3, IRAM comes out of the same internal RAM as the heap, and the controller's code goes in IRAM by default (+21.7 KB).
- **Starting it crashed the device every time.** The controller asks for one contiguous 30,720-byte block at start (`emi.c`), and the firmware's largest free block is about 31.7 KB at best, less once anything else has run. The failed allocation ends in an assert that spins with interrupts off, until the interrupt watchdog resets the device. That is the "loop in ROM" (`r_lld_core_init`) first seen. Arduino's own precompiled framework does the same.

We set Bluetooth up differently:

1. **The controller runs from flash** (`CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY`): its code stays out of IRAM (2.3 KB of it must stay), and its memory comes from the heap only once it starts. ESP-IDF then links a different controller library and leaves out the ROM's controller functions. Arduino's precompiled list of libraries and linker scripts doesn't follow the setting, so `scripts/ble_controller_flash.py` does it after the framework's: it links `libbtdm_app_flash.a` instead of `libbtdm_app.a`, and removes `esp32s3.rom.bt_funcs.ld`. Without the first the controller refuses to start ("need flash lib"); without the second it calls ROM code whose data it never set up (a null pointer in `r_rwip_init`).
2. **The controller's memory is released at boot unless Bluetooth is on.** Arduino asks `bleInUse()` before `setup()`; false gives the controller's reserved memory back to the heap for good. The setting is read from NVS there.
3. **NimBLE is cut to what a companion needs**: one connection and two bonds, the peripheral role only, no extended advertising, 8 buffers of each kind instead of 12 to 30, two controller activities instead of six (`platformio.ini`). As it comes, BLE running took about 70 KB and stopping it left the heap fragmented; cut down, about 50 KB, given back whole.
4. **Bluetooth or Wi-Fi, not both** (M6, Q331). Even cut down, BLE takes about 50 KB running, and Wi-Fi with the VPN about 40 KB.
5. **The firmware makes room for it** (M6, Q334). Linked and off, Bluetooth still takes about 6 KB, enough to keep IRC on TLS from starting beside the mesh and the VPN. So:
   - The update task (7 KB of stack) exists only while it has work: a check, an install, an Update File being received, an installed update waiting for its restart. The main loop listens on port 3232 and starts the task for a connection. A flag set before the task is made, and cleared by the task as it ends, says whether it is there.
   - Stacks are cut to what they use, with room to spare: esp_timer 8 → 3.5 KB and the FreeRTOS timer task 3.1 → 2 KB (ESP-IDF's defaults; Arduino's are larger, and nothing of ours runs on either), Arduino's network event task 4 → 3 KB (`ARDUINO_NETWORK_EVENT_TASK_STACK_SIZE`), the Debug Console's 6 → 4.5 KB.

## Consequences

- With Bluetooth linked and off, the mesh Sending and the VPN up, the firmware has **74.6–75.2 KB free at idle, against 64.5–65.4 KB for v0.27.0**, and IRC on TLS beside them doesn't go as low as before (6.6 KB at the lowest, 3.4 KB on v0.27.0). One firmware for everyone; M6's fallback of a second "with Bluetooth" firmware (Q333) isn't needed.
- With Bluetooth on and Wi-Fi off, 46.7 KB is left free while advertising with the mesh listening, and the largest block stays 31.7 KB: above the 40 KB steady floor of G1, Q86. What a connected phone adds isn't measured yet (M6 step 3).
- **Turning Bluetooth on takes a restart**, since its memory is released at boot when it is off. Stopping it gives the memory back whole, so turning it off needn't.
- The firmware grows by about 370 KB, to about 91% of its app slot (measured on the probe build, whose verbose logging adds some of that).
- The link fix depends on how Arduino's build lists the controller library and the ROM linker scripts. A framework update that changes either can break the build or, worse, the controller's start: `scripts/ble_controller_flash.py` prints what it changed, and an update must be tried with Bluetooth on.
- The update task's stack is now taken when it is needed: a check or an install starts only if the 7 KB can be had, and is refused ("not enough memory") otherwise. An Update File pushed while memory is short is refused too: `install()` used a throwing `new`, which aborted the device.
- The stack sizes are measured, not proven. A new caller on one of them (an esp_timer callback of ours, heavier Wi-Fi event handlers, a bigger console command) must check `tasks` for its free stack.
- Bluetooth's settings and the stacks' are part of the rebuilt framework's `custom_sdkconfig`, so changing them costs a 4-minute framework rebuild (ADR 0006). One of them, the FreeRTOS timer task's, must also be given under its legacy name: the generated `sdkconfig.defaults` repeats it after ours, with Arduino's value, and the last one wins.
