# M5Cardputer 1.1.1, an Arduino library without an ESP-IDF build file.
set(dir ${CMAKE_CURRENT_LIST_DIR}/../../third_party/M5Cardputer/src)
file(GLOB_RECURSE srcs ${dir}/*.cpp ${dir}/*.c)
idf_component_register(SRCS ${srcs}
                       INCLUDE_DIRS ${dir}
                       REQUIRES espressif__arduino-esp32 m5stack__m5unified m5stack__m5gfx)
