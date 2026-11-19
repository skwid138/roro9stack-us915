# With CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY, ESP-IDF links the controller's flash build (libbtdm_app_flash.a),
# but pioarduino's Arduino link still names libbtdm_app.a, and the controller refuses to start ("Controller
# lib error, need flash lib"). Swap the one for the other in the link (M6, step 1).
#
# Not in the framework's rebuild pass ("Build"): ESP-IDF's own link of its dummy app already takes the flash
# library and leaves out bt_funcs.ld, and the Arduino pass that follows loads this script again.
Import("env")  # noqa: F821
import os
import sys


def link_controller_from_flash(env):
    platform = env.PioPlatform()
    lib_dir = os.path.join(platform.get_package_dir("framework-espidf"), "components", "bt", "controller",
                           "lib_esp32c3_family", "esp32s3")

    libs = env.get("LIBS", [])
    flags = env.get("LINKFLAGS", [])
    in_libs = sum(str(lib) in ("btdm_app", "-lbtdm_app") for lib in libs)
    in_flags = sum(f == "-lbtdm_app" for f in flags)
    swapped = in_libs + in_flags
    env.Replace(LIBS=["btdm_app_flash" if str(lib) in ("btdm_app", "-lbtdm_app") else lib for lib in libs])
    env.Prepend(LIBPATH=[lib_dir])
    env.Replace(LINKFLAGS=["-lbtdm_app_flash" if f == "-lbtdm_app" else f for f in flags])
    print("ble_controller_flash: linking libbtdm_app_flash.a from %s: btdm_app swapped %d time(s) in LIBS, %d in LINKFLAGS"
          % (lib_dir, in_libs, in_flags))

    # ESP-IDF leaves out the ROM's controller functions (esp32s3.rom.bt_funcs.ld) in that mode: the flash
    # library has its own. Arduino's prebuilt list of linker scripts still names it, and the controller then
    # calls ROM code whose data it never set up (a null pointer in r_rwip_init).
    flags = env.get("LINKFLAGS", [])
    cleaned = []
    i = 0
    while i < len(flags):
        if flags[i] == "-T" and i + 1 < len(flags) and str(flags[i + 1]).endswith("rom.bt_funcs.ld"):
            i += 2
            continue
        if str(flags[i]).endswith("rom.bt_funcs.ld"):
            i += 1
            continue
        cleaned.append(flags[i])
        i += 1
    env.Replace(LINKFLAGS=cleaned)
    removed = len(flags) - len(cleaned)
    print("ble_controller_flash: without esp32s3.rom.bt_funcs.ld: " + str(removed) + " flag(s) removed")

    # Either count at 0 means the framework's link no longer looks as this script expects (a framework
    # update): the firmware would build, and the controller fail to start. The build stops instead (ADR 0012).
    if not swapped or not removed:
        print("ble_controller_flash: the link has changed, nothing to swap or remove: see ADR 0012", file=sys.stderr)
        sys.exit(1)


if env.subst("$ARDUINO_LIB_COMPILE_FLAG") != "Build":  # noqa: F821
    link_controller_from_flash(env)  # noqa: F821
