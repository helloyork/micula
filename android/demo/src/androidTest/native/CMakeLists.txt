add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../../cpp" "${CMAKE_CURRENT_BINARY_DIR}/demo")
target_sources(micula_android PRIVATE "${CMAKE_CURRENT_LIST_DIR}/layers.cpp")
