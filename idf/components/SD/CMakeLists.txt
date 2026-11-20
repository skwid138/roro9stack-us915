# Our copy of Arduino-ESP32's SD library (lib/SD, ADR 0007), in place of the framework's.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../../lib/SD/src)
file(GLOB srcs ${dir}/*.cpp ${dir}/*.c)
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES espressif__arduino-esp32 fatfs sdmmc)
