cmake_minimum_required(VERSION 3.16)

# Device image. Build from this directory after sourcing ESP-IDF:
#   idf.py set-target esp32s3
#   idf.py build
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(totem)
