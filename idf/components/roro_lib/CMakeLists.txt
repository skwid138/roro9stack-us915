# Our libraries in lib/, with upstream MeshCore (lib/meshcore_upstream,
# its library.json: -I port): one component, as lib/mesh uses MeshCore and MeshCore's port uses our
# SHA-256 and AES.
set(root ${CMAKE_CURRENT_LIST_DIR}/../../..)
# CONFIGURE_DEPENDS: a file added or removed is found by the next build. Not in ESP-IDF's first pass over
# this file (script mode, where it is refused).
set(configure_depends CONFIGURE_DEPENDS)
if(CMAKE_SCRIPT_MODE_FILE)
    set(configure_depends)
endif()
file(GLOB libs ${configure_depends} LIST_DIRECTORIES true ${root}/lib/*)
set(srcs)
set(incs)
foreach(dir ${libs})
    get_filename_component(name ${dir} NAME)
    if(NOT IS_DIRECTORY ${dir}/src)
        continue()
    endif()
    file(GLOB_RECURSE found ${configure_depends} ${dir}/src/*.cpp ${dir}/src/*.c)
    list(APPEND srcs ${found})
    list(APPEND incs ${dir}/src)
endforeach()
list(APPEND incs ${root}/lib/meshcore_upstream/port ${root}/lib/meshcore_upstream/arduino_shim)

# The version header: idf/build.sh writes it from `git describe` before each build, as scripts/version.py
# does for the host tests. A build without it says so.
set(header ${root}/lib/version/src/version_generated.h)
if(NOT EXISTS ${header})
    file(WRITE ${header} "#define RORO_VERSION \"unknown\"\n")
endif()

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${incs}
                       REQUIRES espressif__libsodium mbedtls)
