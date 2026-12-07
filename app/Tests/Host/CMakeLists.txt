cmake_minimum_required(VERSION 3.10)
project(fahrplan-host-tests C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The schedule/now-next layer is deliberately SDK-free, so these tests need no SDK
# and no watch - only the app's own headers. That is what makes them the fast
# signal: milliseconds, on any machine, with no toolchain.
list(APPEND TEST_INCLUDE_DIRS
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
)

set(LIBS_SOURCES ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Sources)

add_executable(schedule_test schedule_test.cpp ${LIBS_SOURCES}/Schedule.cpp)
target_include_directories(schedule_test PRIVATE ${TEST_INCLUDE_DIRS})

add_executable(nownext_test nownext_test.cpp
    ${LIBS_SOURCES}/Schedule.cpp
    ${LIBS_SOURCES}/NowNext.cpp)
target_include_directories(nownext_test PRIVATE ${TEST_INCLUDE_DIRS})
