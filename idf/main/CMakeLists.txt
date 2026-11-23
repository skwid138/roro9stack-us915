# The firmware's own code: everything in src/. Our libraries come first in REQUIRES, so that their headers
# are found before the framework's (bt has a settings.h of its own).
set(root ${CMAKE_CURRENT_LIST_DIR}/../..)
# CONFIGURE_DEPENDS: a file added or removed is found by the next build. Not in ESP-IDF's first pass over
# this file (script mode, where it is refused).
set(configure_depends CONFIGURE_DEPENDS)
if(CMAKE_SCRIPT_MODE_FILE)
    set(configure_depends)
endif()
file(GLOB_RECURSE srcs ${configure_depends} ${root}/src/*.cpp ${root}/src/*.c)

idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${root}/src
                       REQUIRES roro_lib RadioLib LibSSH-ESP32 wireguard
                                m5stack__m5unified m5stack__m5gfx espressif__libsodium
                                app_update bt esp_adc esp_driver_gpio esp_driver_rmt esp_driver_sdspi esp_driver_spi esp_driver_uart
                                esp_driver_tsens esp_driver_usb_serial_jtag esp_http_server
                                esp_netif esp_partition esp_timer esp_wifi espcoredump fatfs lwip mbedtls nvs_flash sdmmc
                                spi_flash vfs)

# platform/card.cpp counts the SD driver's failed writes.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=sdmmc_write_sectors")
