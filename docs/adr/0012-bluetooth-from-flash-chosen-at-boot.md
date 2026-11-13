# Bluetooth runs its controller from flash, and is chosen at boot

M6 has the official MeshCore app drive the device over Bluetooth Low Energy. The rebuilt framework (ADR 0006) already has NimBLE, ESP-IDF's BLE host, and Arduino's BLE library on top of it. Linked as it comes, it didn't fit (M6 step 1, 2026-11-12):

- **It cost about 27 KB of free heap without ever being started.** On the ESP32-S3, IRAM comes out of the same internal RAM as the heap, and the controller's code goes in IRAM by default (+21.7 KB).
- **Starting it crashed the device every time.** The controller asks for one contiguous 30,720-byte block at start (`emi.c`), and the firmware's largest free block is about 31.7 KB at best, less once anything else has run. The failed allocation ends in an assert that spins with interrupts off, until the interrupt watchdog resets the device. That is the "loop in ROM" (`r_lld_core_init`) first seen. Arduino's own precompiled framework does the same.

We set the controller up differently:

1. **The controller runs from flash** (`CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY`): its code stays out of IRAM, and its memory comes from the heap only once it starts. ESP-IDF then links a different controller library and leaves out the ROM's controller functions. Arduino's precompiled list of libraries and linker scripts doesn't follow the setting, so `scripts/ble_controller_flash.py` does it after the framework's: it links `libbtdm_app_flash.a` instead of `libbtdm_app.a`, and removes `esp32s3.rom.bt_funcs.ld`. Without the first the controller refuses to start ("need flash lib"); without the second it calls ROM code whose data it never set up (a null pointer in `r_rwip_init`).
2. **The controller's memory is released at boot unless Bluetooth is on.** Arduino asks `bleInUse()` before `setup()`; false gives the controller's reserved memory back to the heap for good. The setting is read from NVS there, so switching Bluetooth on or off takes a restart.
3. **NimBLE is cut to what a companion needs**: one connection and two bonds, the peripheral role only, no extended advertising, 8 buffers of each kind instead of 12 to 30, two controller activities instead of six (`platformio.ini`). As it comes, BLE running took about 70 KB and stopping it left the heap fragmented; cut down, about 50 KB, given back whole.
4. **Bluetooth or Wi-Fi, not both** (M6, Q331). Even cut down, BLE takes about 50 KB running, and Wi-Fi with the VPN about 40 KB.

## Consequences

- With Bluetooth off, the firmware has about 7 KB less free heap than v0.27.0 (58.8 against 65–66.8 KB at idle with the VPN up), and the same largest block, 31.7 KB: under Q332's 8 KB. One firmware for everyone; Q333's second "with Bluetooth" firmware isn't needed.
- With Bluetooth on and Wi-Fi off, 46.7 KB is left free while advertising, with the mesh listening, and the largest block stays 31.7 KB: above the 40 KB steady floor of Q86. What a connected phone adds isn't measured yet (M6 step 3).
- **Turning Bluetooth on takes a restart**, since its memory is released at boot when it is off. Stopping it gives the memory back whole (94.8 KB free, the largest block 31.7 KB, as before it started), so turning it off needn't.
- The firmware grows by about 370 KB, to 91% of its app slot (measured on the probe build, whose verbose logging adds some of that). The room left for later milestones is about 290 KB.
- The link fix depends on how Arduino's build lists the controller library and the ROM linker scripts. A framework update that changes either can break the build or, worse, the controller's start: `scripts/ble_controller_flash.py` says how many flags it changed, and an update must be tried with Bluetooth on.
- Bluetooth's settings are part of the rebuilt framework's `custom_sdkconfig`, so changing them costs a 4-minute framework rebuild (ADR 0006).
