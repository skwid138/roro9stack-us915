# RadioLib 7.8.1 without any of its hardware layers: ours is src/platform/radio_hal (ESP-IDF's SPI bus driver,
# shared with the card). RadioLib's own ESP-IDF build file builds its ESP-IDF HAL, which drives the SPI
# registers itself.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/RadioLib/src)
file(GLOB_RECURSE srcs ${dir}/*.cpp)
list(FILTER srcs EXCLUDE REGEX "/hal/")
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES esp_driver_gpio esp_driver_spi esp_timer)
