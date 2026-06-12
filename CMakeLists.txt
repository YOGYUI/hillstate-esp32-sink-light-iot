cmake_minimum_required(VERSION 3.5)

set(FIRMWARE_VERSION "1.0.0")

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(yogyui-esp32-sink-light)

idf_build_set_property(COMPILE_OPTIONS "-Wformat=0" APPEND)
idf_build_set_property(COMPILE_DEFINITIONS "FIRMWARE_VERSION=\"${FIRMWARE_VERSION}\"" APPEND)