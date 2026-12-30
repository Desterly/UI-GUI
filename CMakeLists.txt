# Builds the touchscreen application, and its tests with -DU1_GUI_TESTS=ON. The libraries are downloaded as source.

cmake_minimum_required(VERSION 3.22)
project(u1_gui VERSION 0.1.0 LANGUAGES C CXX ASM)

include(FetchContent)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
# GCC 15 and later use C23 by default, and Paho MQTT C does not build with it.
set(CMAKE_C_STANDARD 17)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_SKIP_RPATH ON)

# All libraries become part of the program, so that nothing has to be installed on the printer.
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(LV_BUILD_CONF_PATH "${CMAKE_CURRENT_SOURCE_DIR}/config/lv_conf.h" CACHE FILEPATH "")
set(CONFIG_LV_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_BUILD_DEMOS OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG OFF CACHE BOOL "" FORCE)
set(CONFIG_LV_USE_THORVG_INTERNAL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(lvgl
    URL https://codeload.github.com/lvgl/lvgl/tar.gz/refs/tags/v9.6.1
    URL_HASH SHA256=5ceff62b9d773b9c7b6e4f5ff062433c38283a5cc902ebff31dcc8ff19d9d7b8)
FetchContent_MakeAvailable(lvgl)

set(BUILD_APPS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(DISABLE_EXTRA_LIBS ON CACHE BOOL "" FORCE)
FetchContent_Declare(jsonc
    URL https://s3.amazonaws.com/json-c_releases/releases/json-c-0.17.tar.gz
    URL_HASH SHA256=7550914d58fb63b2c3546f3ccfbe11f1c094147bd31a69dcd23714d7956159e6)
FetchContent_MakeAvailable(jsonc)

# The cloud and camera indicators read the printer's local MQTT notifications.
# CMake 4 refuses this release otherwise.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
set(PAHO_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(PAHO_ENABLE_CPACK OFF CACHE BOOL "" FORCE)
set(PAHO_WITH_SSL OFF CACHE BOOL "" FORCE)
set(PAHO_BUILD_SHARED OFF CACHE BOOL "" FORCE)
set(PAHO_BUILD_STATIC ON CACHE BOOL "" FORCE)
FetchContent_Declare(paho
    URL https://codeload.github.com/eclipse-paho/paho.mqtt.c/tar.gz/refs/tags/v1.3.13
    URL_HASH SHA256=47c77e95609812da82feee30db435c3b7c720d4fd3147d466ead126e657b6d9c)
FetchContent_MakeAvailable(paho)
find_package(Threads REQUIRED)

# Their licenses ask for these texts to come with the program. --licenses prints them.
file(READ "${lvgl_SOURCE_DIR}/LICENCE.txt" LVGL_LICENSE)
file(READ "${jsonc_SOURCE_DIR}/COPYING" JSONC_LICENSE)
file(READ "${paho_SOURCE_DIR}/edl-v10" PAHO_LICENSE)
file(READ src/ui/icons/LICENSE ICONS_LICENSE)
file(READ src/ui/fonts/LICENSE FONTS_LICENSE)
configure_file(config/notices.hpp.in generated/notices.hpp @ONLY)

# Everything except main() is a library, so that the tests link the same code.
add_library(u1-gui-core STATIC
    src/app/display.cpp
    src/device/device_indicators.cpp
    src/device/job_runner.cpp
    src/device/storage.cpp
    src/device/supplicant.cpp
    src/device/system.cpp
    src/device/wifi.cpp
    src/preview/print_preview.cpp
    src/printer/calibration.cpp
    src/printer/commands.cpp
    src/printer/connection.cpp
    src/printer/filament_catalog.cpp
    src/printer/job_file.cpp
    src/printer/offset_guide.cpp
    src/printer/queries.cpp
    src/printer/spools.cpp
    src/printer/state.cpp
    src/printer/status.cpp
    src/ui/alerts.cpp
    src/ui/dialogs.cpp
    src/ui/dials.cpp
    src/ui/glyphs.cpp
    src/ui/menu.cpp
    src/ui/preview_loader.cpp
    src/ui/print_draft.cpp
    src/ui/screen.cpp
    src/ui/settings_store.cpp
    src/ui/sleeper.cpp
    src/ui/theme.cpp
    src/ui/thumbnail.cpp
    src/ui/translator.cpp
    src/ui/ui.cpp
    src/ui/widgets.cpp
    src/ui/fonts/gauges_body.c
    src/ui/fonts/gauges_huge.c
    src/ui/fonts/gauges_large.c
    src/ui/fonts/gauges_small.c
    src/ui/fonts/gauges_strong.c
    src/ui/fonts/gauges_title.c
    src/ui/themes/gauges.cpp
    src/ui/screens/calibration.cpp
    src/ui/screens/controls.cpp
    src/ui/screens/device.cpp
    src/ui/screens/filament.cpp
    src/ui/screens/files.cpp
    src/ui/screens/home.cpp
    src/ui/screens/job.cpp
    src/ui/screens/network.cpp
    src/ui/screens/service.cpp
    src/ui/screens/settings.cpp
    src/ui/screens/spools.cpp
    src/ui/screens/status.cpp
    src/ui/screens/timelapse.cpp
    src/util/file.cpp
    src/util/process.cpp)
target_include_directories(u1-gui-core PUBLIC src "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(u1-gui-core SYSTEM PUBLIC "${jsonc_SOURCE_DIR}" "${jsonc_BINARY_DIR}" "${paho_SOURCE_DIR}/src")
target_compile_definitions(u1-gui-core PUBLIC U1_GUI_VERSION="${PROJECT_VERSION}")
target_compile_options(u1-gui-core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(u1-gui-core PUBLIC lvgl::lvgl json-c paho-mqtt3c-static Threads::Threads m)

add_executable(u1-gui src/main.cpp)
target_link_libraries(u1-gui PRIVATE u1-gui-core)
target_compile_options(u1-gui PRIVATE -Wall -Wextra -Wpedantic)
# With the C and C++ libraries inside, the program does not depend on the versions that a firmware has.
option(U1_GUI_STATIC "Link the C and C++ libraries into the program" OFF)
if(U1_GUI_STATIC)
    target_link_options(u1-gui PRIVATE -static)
endif()
set_target_properties(u1-gui PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

# Saves a picture of every screen. It is a program of its own, so that nothing of it goes to the printer.
add_executable(u1-gui-preview EXCLUDE_FROM_ALL src/app/gallery_main.cpp src/app/gallery.cpp)
target_link_libraries(u1-gui-preview PRIVATE u1-gui-core)
target_compile_options(u1-gui-preview PRIVATE -Wall -Wextra -Wpedantic)
set_target_properties(u1-gui-preview PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")

option(U1_GUI_TESTS "Build the tests" OFF)
if(U1_GUI_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
