cmake_minimum_required(VERSION 3.16)
option(PASSPORT_SLEEP_PROBE "Manual bounded sleep experiments (debug only)" OFF)
if(PASSPORT_SLEEP_PROBE AND NOT PASSPORT_DEBUG_TOOLS)
    message(FATAL_ERROR "PASSPORT_SLEEP_PROBE requires PASSPORT_DEBUG_TOOLS")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)

# 固件语义版本。不设的话 IDF 会用 git describe 当项目版本，
# 结果"关于"页里"固件"和"构建"显示同一串，容易误解。
set(PROJECT_VER "0.1.0")

project(PassportOS)
