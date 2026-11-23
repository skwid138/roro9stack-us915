# roro9stack, built by ESP-IDF (idf/README.md, ADR 0013). Through idf/build.sh, which writes the version
# and passes RORO_VARIANT.
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Given to every file. MeshCore's tables (lib/meshcore_upstream): 24 nodes in RAM (M4, Q297, Q313), Public
# and 7 more channels (Q298), one connection (room-server logins); they change its classes' layout: the
# same everywhere, the host tests' included (platformio.ini).
set(definitions
    CONFIG_WIREGUARD_MAX_SRC_IPS=4
    MAX_CONTACTS=24
    MAX_GROUP_CHANNELS=8
    MAX_CONNECTIONS=1)
# The kind of build (idf/build.sh): a release may only transmit 10% of the time, any other cap doesn't
# compile (lib/lora/src/airtime_cap.h, M5, Q305); airtime-test, development only, caps it at 0.1% of the
# hour (3.6 s) to see the cap reached in a few packets, into a dummy load, through attenuators or in a
# shielded box; its pacing is set apart, or MeshCore would wait 999 T after T.
set(RORO_VARIANT "dev" CACHE STRING "dev, release or airtime-test")
if(RORO_VARIANT STREQUAL "release")
    list(APPEND definitions RORO_RELEASE_BUILD)
elseif(RORO_VARIANT STREQUAL "airtime-test")
    list(APPEND definitions MESH_AIRTIME_CAP_PERMILLE=1 MESH_AIRTIME_FACTOR=1)
elseif(NOT RORO_VARIANT STREQUAL "dev")
    message(FATAL_ERROR "RORO_VARIANT: dev, release or airtime-test, not ${RORO_VARIANT}")
endif()
# One value: given as separate arguments, only the first is kept.
idf_build_set_property(COMPILE_DEFINITIONS "${definitions}" APPEND)

# Only main and what it requires.
set(COMPONENTS main)

# Warnings aren't errors (but return-type, below): ESP-IDF starts with -Werror (made -Werror=all in
# project() by CONFIG_COMPILER_DISABLE_DEFAULT_ERRORS).
idf_build_replace_option_from_property(COMPILE_OPTIONS "-Werror" "")

project(roro9stack)

# Every setting sdkconfig.defaults asks for holds, or the build stops here.
idf_build_get_property(python PYTHON)
execute_process(COMMAND ${python} ${CMAKE_CURRENT_LIST_DIR}/check_sdkconfig.py
                        ${CMAKE_CURRENT_LIST_DIR}/sdkconfig.defaults ${SDKCONFIG}
                RESULT_VARIABLE sdkconfig_check)
if(NOT sdkconfig_check EQUAL 0)
    message(FATAL_ERROR "sdkconfig.defaults: a setting doesn't hold (above)")
endif()

# Our code and the libraries built from source: return-type is an error; C++20 (gnu++2a), where ESP-IDF
# 5.5 takes gnu++2b.
foreach(name main roro_lib RadioLib LibSSH-ESP32 wireguard m5stack__m5unified m5stack__m5gfx)
    idf_component_get_property(lib ${name} COMPONENT_LIB)
    target_compile_options(${lib} PRIVATE -Werror=return-type $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++2a>)
endforeach()
