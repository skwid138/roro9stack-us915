# esphome/wireguard 0.4.8, its own build file but for libsodium: ESP-IDF refuses two libsodium components,
# and the Arduino component already brings Espressif's (which has the X25519 WireGuard uses).
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/wireguard)
idf_component_register(
    SRCS ${dir}/src/crypto.c
         ${dir}/src/crypto/refc/blake2s.c
         ${dir}/src/crypto/refc/chacha20.c
         ${dir}/src/crypto/refc/chacha20poly1305.c
         ${dir}/src/crypto/refc/poly1305-donna.c
         ${dir}/src/esp_wireguard.c
         ${dir}/src/wireguard.c
         ${dir}/src/wireguardif.c
         ${dir}/src/wireguard-platform.c
    INCLUDE_DIRS ${dir}/include ${dir}/src
    REQUIRES lwip
    PRIV_REQUIRES esp_netif mbedtls espressif__libsodium)
target_compile_options(${COMPONENT_LIB} PRIVATE -Wno-unused-result)
