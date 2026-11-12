# With CONFIG_BT_CTRL_RUN_IN_FLASH_ONLY, ESP-IDF links the controller's flash build (libbtdm_app_flash.a),
# but pioarduino's Arduino link still names libbtdm_app.a, and the controller refuses to start ("Controller
# lib error, need flash lib"). Swap the one for the other in the link (M6, step 1).
Import("env")  # noqa: F821
import os

platform = env.PioPlatform()  # noqa: F821
lib_dir = os.path.join(platform.get_package_dir("framework-espidf"), "components", "bt", "controller",
                       "lib_esp32c3_family", "esp32s3")


def swap(libs):
    return ["btdm_app_flash" if str(lib) in ("btdm_app", "-lbtdm_app") else lib for lib in libs]


env.Replace(LIBS=swap(env.get("LIBS", [])))  # noqa: F821
env.Prepend(LIBPATH=[lib_dir])  # noqa: F821
flags = env.get("LINKFLAGS", [])  # noqa: F821
env.Replace(LINKFLAGS=["-lbtdm_app_flash" if f == "-lbtdm_app" else f for f in flags])  # noqa: F821
print("ble_controller_flash: linking libbtdm_app_flash.a from " + lib_dir)
