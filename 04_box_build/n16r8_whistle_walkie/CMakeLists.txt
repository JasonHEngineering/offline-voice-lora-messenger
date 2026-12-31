cmake_minimum_required(VERSION 3.16)
# The speech engine is shared by 01_stt_standalone and 04_box_build.
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../shared/components")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(whistle_walkie)
