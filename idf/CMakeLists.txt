# roro9stack built by ESP-IDF itself, without Arduino (idf/README.md).
# The PlatformIO build (platformio.ini) is unchanged and remains the one releases are made with.
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# What platformio.ini's build_flags gave every file. MeshCore's tables (lib/meshcore_upstream) change its
# classes' layout: the same everywhere.
set(definitions
    CONFIG_WIREGUARD_MAX_SRC_IPS=4
    MAX_CONTACTS=24
    MAX_GROUP_CHANNELS=8
    MAX_CONNECTIONS=1)
# One value: given as separate arguments, only the first is kept.
idf_build_set_property(COMPILE_DEFINITIONS "${definitions}" APPEND)

# Only main and what it requires.
set(COMPONENTS main)

# Warnings aren't errors, as in PlatformIO's build (but return-type, below): ESP-IDF starts with -Werror (made
# -Werror=all in project() by CONFIG_COMPILER_DISABLE_DEFAULT_ERRORS).
idf_build_replace_option_from_property(COMPILE_OPTIONS "-Werror" "")

project(roro9stack)

# The components PlatformIO builds from source, built as it builds them: return-type is an error; C++20
# (gnu++2a), where ESP-IDF 5.5 takes gnu++2b.
foreach(name main roro_lib RadioLib LibSSH-ESP32 wireguard m5stack__m5unified m5stack__m5gfx)
    idf_component_get_property(lib ${name} COMPONENT_LIB)
    target_compile_options(${lib} PRIVATE -Werror=return-type $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++2a>)
endforeach()
