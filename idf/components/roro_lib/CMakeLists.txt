# Our libraries in lib/ but SD (a component of its own), with upstream MeshCore (lib/meshcore_upstream,
# its library.json: -I port): one component, as lib/mesh uses MeshCore and MeshCore's port uses our
# SHA-256 and AES. The version header is written as scripts/version.py writes it.
set(root ${CMAKE_CURRENT_LIST_DIR}/../../..)
file(GLOB libs LIST_DIRECTORIES true ${root}/lib/*)
set(srcs)
set(incs)
foreach(dir ${libs})
    get_filename_component(name ${dir} NAME)
    if(name STREQUAL "SD" OR NOT IS_DIRECTORY ${dir}/src)
        continue()
    endif()
    file(GLOB_RECURSE found ${dir}/src/*.cpp ${dir}/src/*.c)
    list(APPEND srcs ${found})
    list(APPEND incs ${dir}/src)
endforeach()
list(APPEND incs ${root}/lib/meshcore_upstream/port ${root}/lib/meshcore_upstream/arduino_shim)

execute_process(COMMAND git describe --tags --always --dirty WORKING_DIRECTORY ${root}
                OUTPUT_VARIABLE version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT version)
    set(version unknown)
endif()
string(APPEND version "-idf")  # the trial's builds, told apart from PlatformIO's
set(header ${root}/lib/version/src/version_generated.h)
set(text "#define RORO_VERSION \"${version}\"\n")
if(EXISTS ${header})
    file(READ ${header} old)
endif()
if(NOT old STREQUAL text)
    file(WRITE ${header} "${text}")
endif()

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${incs}
                       REQUIRES espressif__libsodium mbedtls)
