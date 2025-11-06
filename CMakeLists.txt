cmake_minimum_required(VERSION 3.16.0)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# aponta para a pasta que contém o CMakeLists.txt do driver
set(EXTRA_COMPONENT_DIRS "components/esp-idf-sx127x")

project(hello_world)