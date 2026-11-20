# roro9stack built by ESP-IDF itself, Arduino-ESP32 as a component: the trial of Route 1 (idf/README.md).
# The PlatformIO build (platformio.ini) is unchanged and remains the one releases are made with.
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# What platformio.ini's build_flags and the board (m5stack-stamps3) give every file, framework included.
# ARDUINO, ARDUINO_ARCH_ESP32, ESP32 and ARDUINO_BOARD come from the Arduino component itself. Its
# registry package has only the generic boards: the variant is esp32s3 (sdkconfig.defaults), whose
# pins_arduino.h differs from m5stack_stamp_s3's only in defaults nothing here uses (SDA/SCL, SS/MOSI/
# MISO/SCK, the RGB LED's pin, the A/T/G pin names).
set(definitions
    ARDUINO_M5Stack_StampS3
    ARDUINO_PARTITION_default_8MB
    F_CPU=240000000L
    ARDUINO_USB_MODE=1
    ARDUINO_USB_CDC_ON_BOOT=1
    ARDUINO_NETWORK_EVENT_TASK_STACK_SIZE=3072
    CONFIG_WIREGUARD_MAX_SRC_IPS=4
    MAX_CONTACTS=24
    MAX_GROUP_CHANNELS=8
    MAX_CONNECTIONS=1)
# One value: given as separate arguments, only the first is kept.
idf_build_set_property(COMPILE_DEFINITIONS "${definitions}" APPEND)

# Arduino's core_version.h, which its releases are packaged with and its registry component lacks: the
# same file as PlatformIO's 3.3.12 (whose sources are otherwise the same). M5GFX reads
# ARDUINO_ESP32_GIT_VER from it to choose how it shares the I2C port with Wire; without it the internal
# I2C bus fails (no keyboard, no motion sensor).
idf_build_set_property(COMPILE_OPTIONS "-I${CMAKE_CURRENT_LIST_DIR}/arduino" APPEND)

# Only main and what it requires. The Arduino component's manifest still brings RainMaker, Zigbee, esp-sr,
# OpenThread and more: they are compiled (about 2,400 steps in all) but nothing links them.
set(COMPONENTS main)

# Warnings aren't errors, as in PlatformIO's build (but return-type, below): ESP-IDF starts with -Werror (made
# -Werror=all in project() by CONFIG_COMPILER_DISABLE_DEFAULT_ERRORS).
idf_build_replace_option_from_property(COMPILE_OPTIONS "-Werror" "")

project(roro9stack)

# The components PlatformIO builds from source, built as it builds them: return-type is an error; C++20
# (gnu++2a), where ESP-IDF 5.5 takes gnu++2b.
foreach(name main roro_lib SD RadioLib M5Cardputer LibSSH-ESP32 wireguard m5stack__m5unified m5stack__m5gfx espressif__arduino-esp32)
    idf_component_get_property(lib ${name} COMPONENT_LIB)
    target_compile_options(${lib} PRIVATE -Werror=return-type $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++2a>)
endforeach()
