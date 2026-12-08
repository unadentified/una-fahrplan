# ScrollMenu with its GUI process built on LVGL. The service is the same
# Software/Libs as ScrollMenu-CMake builds; only the GUI differs. Compare with
# ../ScrollMenu-CMake/CMakeLists.txt: TOUCHGFX_PATH becomes GUI_PATH, and the
# *_GUI SDK variables become *_GUI_LVGL.
cmake_minimum_required(VERSION 3.21)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/build")

# App configuration
#
# APP_NAME is the build identifier, not the name on the watch. The SDK uses it as a CMake
# target name (${APP_NAME}Service.elf, ${APP_NAME}GUI.elf) and passes it unquoted, so a
# space here would split one target into two arguments. The name a wearer sees is
# APP_USER_NAME, which una-app.cmake hands to app_merging.py as -name. The two are
# separate on purpose: the identifier stays short and space-free, the display name reads
# however it should.
set(APP_NAME "Fahrplan")
set(APP_USER_NAME "40C3 Fahrplan")
set(APP_TYPE "Utility")
set(DEV_ID "UNA")
# The app's identity, passed through to app_merging.py as -appid. It is the same value the
# manifest and the simulator carry, and all three are changed together or the built app
# and its manifest describe different apps.
set(APP_ID "390AAE237CD87A65")
set(RESOURCES_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../../Resources")
# Its own output directory, beside the TouchGFX build's Output/: the app
# manifest there is per app.
set(OUTPUT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../../OutputLVGL")
set(LIBS_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../../Libs")
set(GUI_PATH "${CMAKE_CURRENT_SOURCE_DIR}/../LVGL-GUI")

if("$ENV{UNA_SDK}" STREQUAL "")
    message(FATAL_ERROR "UNA_SDK environment variable is not set. Point it at the SDK root.")
endif()

# Includes all build steps and required tools
# Sets toolchain before project
include($ENV{UNA_SDK}/cmake/una-app.cmake)

# Includes sets: SCRIPTS_PATH,
# UNA_SDK_SOURCES_COMMON, UNA_SDK_SOURCES_SERVICE, UNA_SDK_SOURCES_GUI_LVGL,
# UNA_SDK_INCLUDE_DIRS_COMMON, UNA_SDK_INCLUDE_DIRS_SERVICE, UNA_SDK_INCLUDE_DIRS_GUI_LVGL,
# UNA_SDK_DEFINES_GUI_LVGL
include($ENV{UNA_SDK}/cmake/una-sdk.cmake)

# Includes LIBS_SOURCES, LIBS_INCLUDE_DIRS
include(${LIBS_PATH}/libs.cmake)

# Includes GUI_APP_SOURCES, GUI_APP_INCLUDE_DIRS
include(${GUI_PATH}/lvgl-gui.cmake)

project(${APP_NAME})

# Set up version
una_app_setup_version(BUILD_VERSION ${CMAKE_CURRENT_SOURCE_DIR})

# Build service
set(SERVICE_SOURCES
    ${LIBS_SOURCES}
    ${UNA_SDK_SOURCES_COMMON}
    ${UNA_SDK_SOURCES_SERVICE}
)
set(SERVICE_INCLUDE_DIRS
    ${LIBS_INCLUDE_DIRS}
    ${UNA_SDK_INCLUDE_DIRS_COMMON}
    ${UNA_SDK_INCLUDE_DIRS_SERVICE}
)
una_app_build_service(${APP_NAME}Service.elf)

# Build GUI (LVGL)
set(GUI_SOURCES
    ${GUI_APP_SOURCES}
    # The GUI calls Libs functions, not just Libs types: fahrplan::formatAhead (the
    # relative "in 20 min" text) lives in Libs/Sources/RelativeTime.cpp and the screens
    # call it. Omitting this list links on the host simulator - which builds the Libs
    # separately - and fails on the arm target with "undefined reference to
    # fahrplan::formatAhead", after compiling everything. Unused objects are dropped by
    # -ffunction-sections/-gc-sections, so including the whole list costs nothing real.
    ${LIBS_SOURCES}
    ${UNA_SDK_SOURCES_COMMON}
    ${UNA_SDK_SOURCES_GUI_LVGL}
)
set(GUI_INCLUDE_DIRS
    ${LIBS_INCLUDE_DIRS}
    ${UNA_SDK_INCLUDE_DIRS_COMMON}
    ${UNA_SDK_INCLUDE_DIRS_GUI_LVGL}
    ${GUI_APP_INCLUDE_DIRS}
)
set(GUI_COMPILE_DEFINITIONS
    ${UNA_SDK_DEFINES_GUI_LVGL}
    # The About screen prints the build's version, and only the service side was being
    # given the define. Without it here the GUI falls back to its own hardcoded value
    # and the two halves of one build can disagree about what it is.
    BUILD_VERSION="${BUILD_VERSION}"
)
# LVGL's software renderer recurses deeper than TouchGFX; give the GUI task
# more stack than the 10 KB default.
set(GUI_STACK_SIZE "24*1024")
una_app_build_gui(${APP_NAME}GUI.elf)

# Build the complete app using SDK functions
una_app_build_app()
