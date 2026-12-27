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

# The preferences: a text file, parsed and written. The format itself is SDK-free;
# the store around it uses the SDK's IFileSystem, so it links the SDK headers and
# the SDK's own FakeFileSystem, as the schedule store's tests do.
add_executable(uisettings_test uisettings_test.cpp
    ${LIBS_SOURCES}/UiSettings.cpp
    ${LIBS_SOURCES}/Guid.cpp
    ${LIBS_SOURCES}/UiSettingsStore.cpp)
target_include_directories(uisettings_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
    $ENV{UNA_SDK}/Libs/Header
    $ENV{UNA_SDK}/Tests/Host/support)

add_executable(dayfilter_test dayfilter_test.cpp
    ${LIBS_SOURCES}/Schedule.cpp
    ${LIBS_SOURCES}/NowNext.cpp
    ${LIBS_SOURCES}/SnapshotBuilder.cpp
    ${LIBS_SOURCES}/UiSettings.cpp
    ${LIBS_SOURCES}/Guid.cpp)
target_include_directories(dayfilter_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
    $ENV{UNA_SDK}/Libs/Header)

add_executable(titlesplit_test titlesplit_test.cpp ${LIBS_SOURCES}/TitleSplit.cpp)
target_include_directories(titlesplit_test PRIVATE ${TEST_INCLUDE_DIRS})

# The baked abstracts: the decoder, the generated blob, and the store that the Detail
# screen calls. Links the vendored uzlib sources because AbstractStore.cpp includes uzlib.h;
# nothing else in the app may.
add_executable(abstractstore_test abstractstore_test.cpp
    ${LIBS_SOURCES}/AbstractStore.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Sources/Generated/AbstractData.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/tinflate.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/crc32.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/adler32.c)
target_include_directories(abstractstore_test PRIVATE
    ${TEST_INCLUDE_DIRS}
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib)

add_executable(prosewrap_test prosewrap_test.cpp
    ${LIBS_SOURCES}/ProseWrap.cpp
    ${LIBS_SOURCES}/AbstractStore.cpp
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Sources/Generated/AbstractData.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/tinflate.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/crc32.c
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib/adler32.c)
target_include_directories(prosewrap_test PRIVATE
    ${TEST_INCLUDE_DIRS}
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/ThirdParty/uzlib)

add_executable(guid_test guid_test.cpp ${LIBS_SOURCES}/Guid.cpp)
target_include_directories(guid_test PRIVATE ${TEST_INCLUDE_DIRS})

add_executable(schedule_test schedule_test.cpp ${LIBS_SOURCES}/Schedule.cpp ${LIBS_SOURCES}/Guid.cpp)
target_include_directories(schedule_test PRIVATE ${TEST_INCLUDE_DIRS})

add_executable(nownext_test nownext_test.cpp
    ${LIBS_SOURCES}/Schedule.cpp
    ${LIBS_SOURCES}/NowNext.cpp
    ${LIBS_SOURCES}/Guid.cpp
    ${LIBS_SOURCES}/UiSettings.cpp)
target_include_directories(nownext_test PRIVATE ${TEST_INCLUDE_DIRS})

# The store touches IFileSystem, so it needs the SDK headers and the SDK's own
# FakeFileSystem rather than a hand-rolled mock. Guarded so the pure-logic tests above
# still build on a machine without the SDK checked out.
if(DEFINED ENV{UNA_SDK})
    add_executable(schedulestore_test schedulestore_test.cpp
    ${LIBS_SOURCES}/Schedule.cpp
    ${LIBS_SOURCES}/Guid.cpp
    ${LIBS_SOURCES}/ScheduleStore.cpp
    # The programme is compiled into the app now, so these symbols come from the generated
    # file rather than from a pushed one. Without it the link fails with
    # "undefined reference to fahrplan_schedule_baked" - which is the correct failure, and
    # means scripts/embed-schedule.py has not been run.
    ${LIBS_SOURCES}/Generated/ScheduleData.c)
    target_include_directories(schedulestore_test PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
        $ENV{UNA_SDK}/Libs/Header
        $ENV{UNA_SDK}/Tests/Host/support)
endif()

# The snapshot builder emits the app's own message structs, which derive from
# SDK::MessageBase, so it needs the SDK headers too - but no runtime, and no filesystem.
# UiSettings.cpp joins the list because the list page and the detail are built against the
# wearer's saved set: "my day" is a property of the sequence the list walks, not something
# the GUI can add afterwards, and the module is SDK-free like the rest of this layer.
add_executable(snapshot_test snapshot_test.cpp
    ${LIBS_SOURCES}/Schedule.cpp
    ${LIBS_SOURCES}/NowNext.cpp
    ${LIBS_SOURCES}/SnapshotBuilder.cpp
    ${LIBS_SOURCES}/RelativeTime.cpp
    ${LIBS_SOURCES}/Guid.cpp
    ${LIBS_SOURCES}/UiSettings.cpp)

# The hold-to-save timing, with the clock passed in rather than read. Header-only like
# the row-cut test, and SDK-free: milliseconds on any machine.
add_executable(holdtiming_test holdtiming_test.cpp)
target_include_directories(holdtiming_test PRIVATE ${TEST_INCLUDE_DIRS})

# The relative-time ladder. Pure arithmetic, and the one place a five-digit "in 28273 min"
# could reappear without any single file looking wrong.
add_executable(relativetime_test relativetime_test.cpp
    ${LIBS_SOURCES}/RelativeTime.cpp)
target_include_directories(relativetime_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header)
target_include_directories(snapshot_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
    $ENV{UNA_SDK}/Libs/Header)

# The GUI's field-by-field copy of the Snapshot message. Header-only, so no sources: it
# needs the message structs (and so the SDK headers) and the GUI's include directory.
add_executable(snapshotcopy_test snapshotcopy_test.cpp)
target_include_directories(snapshotcopy_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Apps/LVGL-GUI/gui/include
    $ENV{UNA_SDK}/Libs/Header)

# The service's wiring. pushDetail() is the one place the list's numbering (what the GUI
# asks by) and the programme file's numbering (what a PERSON record is keyed by) meet, and
# confusing them credits the wrong speakers with no visible symptom. Service.cpp is
# SDK-facing, so this target links the kernel's Timer and supplies its own kernel doubles -
# and its own compiled programme, because ScheduleStore::speakersFor scans a compiled array
# and a test that wants one speaker per talk has to provide one. The bake is untouched.
if(DEFINED ENV{UNA_SDK})
    add_executable(service_test service_test.cpp
        ${LIBS_SOURCES}/Service.cpp
        ${LIBS_SOURCES}/Schedule.cpp
        ${LIBS_SOURCES}/ScheduleStore.cpp
        ${LIBS_SOURCES}/SnapshotBuilder.cpp
        ${LIBS_SOURCES}/Guid.cpp
        ${LIBS_SOURCES}/NowNext.cpp
        ${LIBS_SOURCES}/RelativeTime.cpp
        ${LIBS_SOURCES}/TitleSplit.cpp
        ${LIBS_SOURCES}/UiSettings.cpp
        ${LIBS_SOURCES}/UiSettingsStore.cpp
        $ENV{UNA_SDK}/Libs/Source/Timer/Timer.cpp)
    target_include_directories(service_test PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
        $ENV{UNA_SDK}/Libs/Header)
    # Logging compiles to nothing, so the target needs no logger symbols and no logger
    # implementation. This switches off log calls only; it changes no code path.
    target_compile_definitions(service_test PRIVATE LOG_LEVEL=0)
endif()
# The Detail's title, walked over the COMMITTED programme: no title may reach the screen that
# shows a talk in full already cut. It links Generated/ScheduleData.c because that file is what
# ships - the point is to test the real data, not a fixture that happens to be short. Guarded
# on the SDK like the store's test: the builder emits the app's message structs.
if(DEFINED ENV{UNA_SDK})
    add_executable(detailtitles_test detailtitles_test.cpp
        ${LIBS_SOURCES}/Schedule.cpp
        ${LIBS_SOURCES}/NowNext.cpp
        ${LIBS_SOURCES}/SnapshotBuilder.cpp
        ${LIBS_SOURCES}/UiSettings.cpp
        ${LIBS_SOURCES}/Guid.cpp
        ${LIBS_SOURCES}/Generated/ScheduleData.c)
    target_include_directories(detailtitles_test PRIVATE
        ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
        $ENV{UNA_SDK}/Libs/Header)
endif()

# The list row's cut carries the marker. Header-only: wrapRowTitle and copyTruncMarked live in
# Messages.hpp so that the rule the GUI draws with is the rule the test proves.
add_executable(listrowcut_test listrowcut_test.cpp)
target_include_directories(listrowcut_test PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/../../Software/Libs/Header
    $ENV{UNA_SDK}/Libs/Header)
