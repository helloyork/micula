cmake_minimum_required(VERSION 3.20)
project(micula_android LANGUAGES CXX)
# Keep NDK compilers bounded when an application brings a large source library.
# Gradle invokes Ninja directly, so --max-workers alone does not limit these.
set_property(GLOBAL APPEND PROPERTY JOB_POOLS micula_compile=3)
if(NOT CMAKE_JOB_POOL_COMPILE)
    set(CMAKE_JOB_POOL_COMPILE micula_compile)
endif()
add_library(micula_android SHARED bridge.cpp)
target_include_directories(micula_android PRIVATE ../../../../../include)
target_compile_features(micula_android PRIVATE cxx_std_17)
target_compile_options(micula_android PRIVATE -fvisibility=hidden)
target_link_options(micula_android PRIVATE -Wl,-z,max-page-size=16384)

set(MICULA_APPLICATION_DIR "" CACHE PATH "C++ app sources to link into the Android host")
if(MICULA_APPLICATION_DIR)
    add_subdirectory("${MICULA_APPLICATION_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/application")
endif()
