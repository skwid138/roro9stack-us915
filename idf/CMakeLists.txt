# roro9stack, built by ESP-IDF (idf/README.md, ADR 0013). Through idf/build.sh, which writes the version
# and passes RORO_VARIANT.
cmake_minimum_required(VERSION 3.16)

set(EXTRA_COMPONENT_DIRS ${CMAKE_CURRENT_LIST_DIR}/components)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# Given to every file: WireGuard's source addresses, and MeshCore's table sizes, from their one header
# (lib/mesh/src/mesh_tables.h), as the host tests are (platformio.ini).
set(definitions
    CONFIG_WIREGUARD_MAX_SRC_IPS=4)
idf_build_set_property(COMPILE_OPTIONS "-include;${CMAKE_CURRENT_LIST_DIR}/../lib/mesh/src/mesh_tables.h" APPEND)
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

# Warnings aren't errors in ESP-IDF and the libraries (but return-type, below), only in our own code
# (below): ESP-IDF starts with -Werror for everything (made -Werror=all in project() by
# CONFIG_COMPILER_DISABLE_DEFAULT_ERRORS).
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

# ESP-IDF's dynamic TLS buffers (ADR 0006) with the fixes its master branch has and 5.5 hasn't
# (patches/esp-idf): a handshake message split over records no longer overflows the heap. Their folder is
# copied into the build folder at each configure, patched there, and mbedTLS is built from the copy.
# ESP-IDF's own tree isn't touched (in CI it would be root's; here, the image's). A patch that no longer
# applies stops the build: ESP-IDF has it by then, and it can be deleted.
set(dynamic_dir "$ENV{IDF_PATH}/components/mbedtls/port/dynamic")
set(patched_idf "${CMAKE_BINARY_DIR}/esp-idf-patched")
set(patched_dynamic "${patched_idf}/components/mbedtls/port/dynamic")
file(GLOB idf_patches CONFIGURE_DEPENDS "${CMAKE_CURRENT_LIST_DIR}/patches/esp-idf/*.patch")
list(SORT idf_patches)
set(staging "${CMAKE_BINARY_DIR}/esp-idf-patching")
file(REMOVE_RECURSE "${staging}")
file(COPY "${dynamic_dir}/" DESTINATION "${staging}/components/mbedtls/port/dynamic")
foreach(patch_file ${idf_patches})
    execute_process(COMMAND patch -p1 -s -N --no-backup-if-mismatch -d "${staging}" -i "${patch_file}" RESULT_VARIABLE patched)
    if(NOT patched EQUAL 0)
        message(FATAL_ERROR "${patch_file} doesn't apply to this ESP-IDF: if it has the fix, delete the patch")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${patch_file}")
endforeach()
file(MAKE_DIRECTORY "${patched_dynamic}")
file(GLOB patched_files RELATIVE "${staging}/components/mbedtls/port/dynamic" "${staging}/components/mbedtls/port/dynamic/*")
foreach(name ${patched_files})  # rewritten only when changed: a configure then recompiles nothing
    file(COPY_FILE "${staging}/components/mbedtls/port/dynamic/${name}" "${patched_dynamic}/${name}" ONLY_IF_DIFFERENT)
endforeach()
file(REMOVE_RECURSE "${staging}")
get_target_property(mbedtls_sources mbedtls SOURCES)
set(swapped 0)
set(sources "")
foreach(source ${mbedtls_sources})
    string(FIND "${source}" "${dynamic_dir}/" at)
    if(at EQUAL 0)
        string(REPLACE "${dynamic_dir}/" "${patched_dynamic}/" source "${source}")
        math(EXPR swapped "${swapped} + 1")
    endif()
    list(APPEND sources "${source}")
endforeach()
if(NOT swapped EQUAL 4)  # esp_mbedtls_dynamic_impl.c, esp_ssl_cli.c, esp_ssl_srv.c, esp_ssl_tls.c
    message(FATAL_ERROR "mbedTLS's dynamic buffer sources: ${swapped} found, 4 expected; ESP-IDF changed")
endif()
set_property(TARGET mbedtls PROPERTY SOURCES "${sources}")

# Our code and the libraries built from source: return-type is an error; C++23 (gnu++23), the project's
# standard. ESP-IDF 6.1.1 takes gnu++26, which waits for the host tests' GCC 14 to catch up: both builds
# have to accept the same code.
foreach(name main roro_lib RadioLib libssh wireguard m5stack__m5unified m5stack__m5gfx)
    idf_component_get_property(lib ${name} COMPONENT_LIB)
    target_compile_options(${lib} PRIVATE -Werror=return-type $<$<COMPILE_LANGUAGE:CXX>:-std=gnu++23>)
endforeach()
# Our own code (main, roro_lib) has no warning, and a new one stops the build (review W9). -Werror alone
# isn't enough: ESP-IDF's -Wno-error=unused-variable and the like hold whatever comes after, so those are
# made errors by name. Sign comparison too, which ESP-IDF turns off for everything (-Wno-sign-compare):
# ours comes after it. Upstream MeshCore, built inside roro_lib, is kept out of it
# (components/roro_lib/CMakeLists.txt); the libraries built from source above keep their warnings as
# warnings.
foreach(name main roro_lib)
    idf_component_get_property(lib ${name} COMPONENT_LIB)
    target_compile_options(${lib} PRIVATE -Werror -Werror=unused-function -Werror=unused-variable
                           -Werror=unused-but-set-variable -Werror=deprecated-declarations -Werror=extra
                           -Wsign-compare)
endforeach()
