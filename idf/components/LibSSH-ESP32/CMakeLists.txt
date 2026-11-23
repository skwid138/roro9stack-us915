# LibSSH-ESP32 5.10.0. Its own CMakeLists.txt builds src/external whole; this one leaves out the curve25519
# and Ed25519 copies there, whose names libsodium's have: LibSSH uses libsodium's, the same functions.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/LibSSH-ESP32/src)
file(GLOB srcs ${dir}/*.c ${dir}/*.cpp ${dir}/threads/*.c ${dir}/external/*.c)
list(FILTER srcs EXCLUDE REGEX "/external/(curve25519_ref|ed25519|fe25519|ge25519|sc25519)\\.c$")
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES lwip mbedtls espressif__libsodium vfs)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-error=format -Wno-error=char-subscripts)
# Its ESP-IDF code paths test ESP32, which Arduino used to define for everything: here only (MeshCore and
# RadioLib take Arduino's paths when it is defined).
target_compile_definitions(${COMPONENT_LIB} PRIVATE ESP32=1)
# A channel's packets 4 KB at most (32 KB as it comes), its window kept at 8 KB: a data packet sits at once in the
# socket's buffer, decrypted, and in the channel's, and an SCP download took the heap to 17 KB, its largest block
# to 6 KB, until a packet found no room and the channel lost its buffer (2026-11-23, patches/LibSSH-ESP32).
target_compile_definitions(${COMPONENT_LIB} PRIVATE CHANNEL_MAX_PACKET=4096)
