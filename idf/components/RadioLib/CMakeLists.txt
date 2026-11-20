# RadioLib 7.8.1 with its Arduino HAL (src/services/radio_service.cpp uses ArduinoHal): RadioLib's own
# ESP-IDF build file builds its ESP-IDF HAL instead.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/RadioLib/src)
file(GLOB_RECURSE srcs ${dir}/*.cpp)
list(FILTER srcs EXCLUDE REGEX "/hal/(ESP-IDF|RPi|RPiPico|Stm32duino)/")
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES espressif__arduino-esp32)
