# The firmware's own code: everything in src/. Our libraries come first in REQUIRES, so that their headers
# are found before the framework's (bt has a settings.h of its own), as PlatformIO orders them.
set(root ${CMAKE_CURRENT_LIST_DIR}/../..)
file(GLOB_RECURSE srcs ${root}/src/*.cpp ${root}/src/*.c)

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${root}/src
                       REQUIRES roro_lib SD RadioLib M5Cardputer LibSSH-ESP32 wireguard
                                espressif__arduino-esp32 espressif__network_provisioning m5stack__m5unified m5stack__m5gfx espressif__libsodium
                                app_update bt esp_http_server esp_netif esp_partition esp_timer esp_wifi
                                espcoredump fatfs lwip mbedtls nvs_flash spi_flash)
