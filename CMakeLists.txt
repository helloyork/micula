cmake_minimum_required(VERSION 3.20)

# The version is written down once, in the header, and read back out of it here. The header owns
# it because the library is header-only: somebody who fetches include/micula and never runs CMake
# still gets the numbers, which a generated header would not give them. See include/micula/version.h.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/include/micula/version.h" _micula_version_lines
     REGEX "^#define MICULA_VERSION_(MAJOR|MINOR|PATCH) ")
# Reading the version is the one thing here that is not re-done by a build: the numbers are baked
# into micula-config-version.cmake at *configure* time, which is what find_package answers with, so
# a bump followed by only a build installs a package that still says the previous version. This is
# what makes editing version.h re-run CMake, which is the only other thing that would.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS include/micula/version.h)
set(_micula_version_parts "")
foreach(_part MAJOR MINOR PATCH)
    # No ^ anchor: file(STRINGS) hands back a list, which reaches string() as one string joined
    # with semicolons, so only the first line would ever be at the start of it.
    string(REGEX MATCH "#define MICULA_VERSION_${_part} ([0-9]+)" _match "${_micula_version_lines}")
    if(NOT _match)
        message(FATAL_ERROR "include/micula/version.h does not define MICULA_VERSION_${_part}")
    endif()
    list(APPEND _micula_version_parts "${CMAKE_MATCH_1}")
endforeach()
list(JOIN _micula_version_parts "." _micula_version)
unset(_match)
unset(_part)

project(micula VERSION ${_micula_version} DESCRIPTION "A small Fluent control set" LANGUAGES CXX)

# Header-only. The target carries the include path, the language level and the system
# libraries; there is nothing to compile until a program includes it.
add_library(micula INTERFACE)
add_library(micula::micula ALIAS micula)
add_library(micula-core INTERFACE)
set_target_properties(micula-core PROPERTIES EXPORT_NAME core)
add_library(micula::core ALIAS micula-core)
target_include_directories(micula-core INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(micula-core INTERFACE cxx_std_17)

target_include_directories(micula INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>)
target_compile_features(micula INTERFACE cxx_std_17)
# window.h calls the wide API throughout, so a consumer has to compile with UNICODE as
# well: without it its own <windows.h> still answers with the A variants, and whatever
# it hands in -- a class name, a font name -- is a byte string these wide calls read as
# UTF-16. On the library rather than on the examples, because the header *is* the
# interface.
if(WIN32)
target_compile_definitions(micula-core INTERFACE UNICODE _UNICODE)
target_link_libraries(micula-core INTERFACE dwrite user32 advapi32)
target_compile_definitions(micula INTERFACE UNICODE _UNICODE)
# `WS_EX_NOREDIRECTIONBITMAP` sits behind `WINVER >= 0x0602` in some SDKs -- MinGW-w64's,
# whose default is lower, is one -- and this window is Windows 10+ by construction. Said
# out loud rather than inherited, so the same source builds under more than one toolchain.
target_compile_definitions(micula INTERFACE WINVER=0x0A00 _WIN32_WINNT=0x0A00)
# MSVC gets these from window.h's #pragma comment lines as well; other toolchains need them
# spelled out. UIAutomationCore is deliberately not here: the four functions used out of it are
# looked up at run time (see the UIA section of window.h), because MinGW-w64 ships no import
# library for it, and a load-time dependency on an export is what frameclock::Resolve exists to
# avoid in the first place.
target_link_libraries(micula INTERFACE
    d2d1 d3d11 dxgi dcomp dwrite dwmapi imm32 windowscodecs user32 gdi32 ole32 oleaut32 advapi32)
elseif(NOT ANDROID)
    message(STATUS "Only micula::core is available here; the Linux GUI backend is not implemented")
endif()

set(_micula_examples_default OFF)
if(WIN32 AND PROJECT_IS_TOP_LEVEL)
    set(_micula_examples_default ON)
endif()
option(MICULA_BUILD_EXAMPLES "Build the Windows examples" ${_micula_examples_default})
# Draw what the layouts worked out, over the pages in the examples: the rectangle each widget was
# arranged into, the rectangle a widget is gliding toward while it is not there yet, the box its own
# layout places children in, and the page's clip. Off by default -- it is a thing to look at while a
# layout is being written rather than a thing to ship -- and a build that has it can still turn it
# off at run time with `micula::debug::layout = false`, without a rebuild.
option(MICULA_DEBUG_LAYOUT "Build the examples with the layout debug overlay" OFF)
if(MICULA_BUILD_EXAMPLES)
    if(NOT WIN32)
        message(FATAL_ERROR "The existing desktop examples require Windows. Android examples are in android/demo.")
    endif()
    # The examples are written against the tree. Each is a *console* program rather than a WIN32
    # one because of its `--dump`: the rectangles a layout came out as are printed instead of drawn,
    # and that needs somewhere to print. Each drops the console it was given when it was launched from
    # Explorer and keeps the one it was launched from a terminal with.
    #
    # nav is the pane's playground: the style, the width, the scrim, the key behaviour and the pane's
    # own button are each a control on the page the window opens on, and the same state can be asked
    # for on the command line. settings is the window in the README screenshot -- a rail, four pages of
    # cards, and the system folder picker behind one of them.
    add_executable(micula-gallery examples/gallery/gallery.cpp)
    target_link_libraries(micula-gallery PRIVATE micula::micula)
    add_executable(micula-nav examples/nav/nav.cpp)
    target_link_libraries(micula-nav PRIVATE micula::micula)
    add_executable(micula-settings examples/settings/settings.cpp)
    target_link_libraries(micula-settings PRIVATE micula::micula)
    add_executable(micula-cards examples/cards/cards.cpp)
    target_link_libraries(micula-cards PRIVATE micula::micula)
    if(MICULA_DEBUG_LAYOUT)
        target_compile_definitions(micula-gallery PRIVATE MICULA_DEBUG_LAYOUT=1)
        target_compile_definitions(micula-nav PRIVATE MICULA_DEBUG_LAYOUT=1)
        target_compile_definitions(micula-settings PRIVATE MICULA_DEBUG_LAYOUT=1)
        target_compile_definitions(micula-cards PRIVATE MICULA_DEBUG_LAYOUT=1)
    endif()
    # The entry point is wmain, which MSVC's linker finds on its own from the subsystem (and from
    # the startup code, for a console program) and MinGW's does not: without -municode it looks for
    # WinMain and the link fails on the one symbol the program never mentions. The folder picker is
    # a shell interface, which MSVC is told about by a `#pragma comment` in settings.cpp and MinGW by
    # naming the library here.
    if(MINGW)
        target_link_options(micula-gallery PRIVATE -municode)
        target_link_options(micula-nav PRIVATE -municode)
        target_link_options(micula-settings PRIVATE -municode)
        target_link_options(micula-cards PRIVATE -municode)
        target_link_libraries(micula-settings PRIVATE shell32)
    endif()
    if(MSVC)
        # /utf-8 because the examples' own strings are Chinese and MSVC reads a source file in the
        # system code page otherwise: on a machine set to 936 that turns every literal in it into
        # mojibake, and the compiler then reports the string as an unterminated one. On the examples
        # rather than on the library, whose headers stay ASCII for exactly this reason -- see the
        # note over glyphs.h.
        target_compile_options(micula-gallery PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(micula-nav PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(micula-settings PRIVATE /W4 /permissive- /utf-8)
        target_compile_options(micula-cards PRIVATE /W4 /permissive- /utf-8)
    endif()
endif()

option(MICULA_BUILD_TESTS "Build portability checks" OFF)
if(MICULA_BUILD_TESTS)
    enable_testing()
    add_executable(micula-core-test tests/core.cpp)
    target_link_libraries(micula-core-test PRIVATE micula::core)
    add_test(NAME micula-core COMMAND micula-core-test)
    add_executable(micula-dispatch-test tests/dispatch.cpp)
    target_link_libraries(micula-dispatch-test PRIVATE micula::core)
    add_test(NAME micula-dispatch COMMAND micula-dispatch-test)
    add_executable(micula-text-indices-test tests/text_indices.cpp)
    target_link_libraries(micula-text-indices-test PRIVATE micula::core)
    add_test(NAME micula-text-indices COMMAND micula-text-indices-test)
    if(WIN32)
        add_executable(micula-toggle-test tests/toggle_switch.cpp)
        target_link_libraries(micula-toggle-test PRIVATE micula::micula)
        add_test(NAME micula-toggle COMMAND micula-toggle-test)
        add_executable(micula-pointer-test tests/pointer.cpp)
        target_link_libraries(micula-pointer-test PRIVATE micula::micula)
        add_test(NAME micula-pointer COMMAND micula-pointer-test)
        add_executable(micula-dropdown-test tests/drop_down.cpp)
        target_link_libraries(micula-dropdown-test PRIVATE micula::micula)
        add_test(NAME micula-dropdown COMMAND micula-dropdown-test)
        add_executable(micula-image-view-test tests/image_view.cpp)
        target_link_libraries(micula-image-view-test PRIVATE micula::micula)
        add_test(NAME micula-image-view COMMAND micula-image-view-test)
        add_executable(micula-app-loop-test tests/app_loop.cpp)
        target_link_libraries(micula-app-loop-test PRIVATE micula::micula)
        add_test(NAME micula-app-loop COMMAND micula-app-loop-test)
        add_executable(micula-shortcut-test tests/shortcut.cpp)
        target_link_libraries(micula-shortcut-test PRIVATE micula::micula)
        add_test(NAME micula-shortcut COMMAND micula-shortcut-test)
    endif()
endif()

include(CMakePackageConfigHelpers)
include(GNUInstallDirs)
install(DIRECTORY include/micula DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(TARGETS micula micula-core EXPORT micula-targets)
install(EXPORT micula-targets FILE micula-config.cmake NAMESPACE micula::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/micula)
# Without this file `find_package(micula 0.2)` is a request nothing can answer: it is what turns
# the version into a check. SameMinorVersion, because this is 0.x -- a minor version may break,
# so a request for one must not be answered with another.
write_basic_package_version_file(
    "${CMAKE_CURRENT_BINARY_DIR}/micula-config-version.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/micula-config-version.cmake"
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/micula)
