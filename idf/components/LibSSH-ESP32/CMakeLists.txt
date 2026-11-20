# LibSSH-ESP32 5.10.0. Its own CMakeLists.txt builds src/external whole; scripts/libssh_filter.py leaves out
# the curve25519 and Ed25519 copies there, whose names libsodium's have, and so does this.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/LibSSH-ESP32/src)
file(GLOB srcs ${dir}/*.c ${dir}/*.cpp ${dir}/threads/*.c ${dir}/external/*.c)
list(FILTER srcs EXCLUDE REGEX "/external/(curve25519_ref|ed25519|fe25519|ge25519|sc25519)\\.c$")
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES espressif__arduino-esp32 mbedtls espressif__libsodium)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=format -Wno-error=char-subscripts)
