get_filename_component(ALASVIEWER_SOURCE "${CMAKE_CURRENT_LIST_DIR}/../../../../../../AlasViewer" ABSOLUTE)
add_subdirectory("${ALASVIEWER_SOURCE}/android/test" "${CMAKE_CURRENT_BINARY_DIR}/alas-tests")
target_sources(micula_android PRIVATE "${CMAKE_CURRENT_LIST_DIR}/navigation.cpp")
