cmake_minimum_required(VERSION 3.20)
project(th95_reimpl CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

add_compile_options(-Wall -Wextra -Wno-unused-parameter)

set(TH95_CORE_SRC
    src/log.cpp
    src/crypto.cpp
    src/lzss.cpp
    src/archive.cpp
    src/formats/score.cpp
    src/formats/replay.cpp
)

add_library(th95-core STATIC ${TH95_CORE_SRC})
target_include_directories(th95-core PUBLIC src)

set(TH95_SIM_SRC
    src/formats/ecl.cpp
    src/scenes/level_sim.cpp
    src/scenes/level_sim_vm.cpp
    src/scenes/level_sim_actor.cpp
    src/scenes/level_sim_laser.cpp
    src/scenes/level_sim_tick.cpp
    src/scenes/level_sim_photo.cpp
)

option(TH95_DIAGNOSTIC "Tag baseline reports as diagnostic builds" OFF)

# Headless deterministic baseline: fixed inputs, per-frame hashes, golden diff.
add_executable(th95-baseline
    tools/baseline.cpp
    src/formats/anm.cpp
    src/platform/gfx.cpp
    src/sim/input_script.cpp
    src/sim/frame_trace.cpp
    src/scenes/scene_table.cpp
    ${TH95_SIM_SRC}
)
target_include_directories(th95-baseline PRIVATE src)
target_link_libraries(th95-baseline PRIVATE th95-core d3d9 gdiplus gdi32 ole32)
if(MINGW)
    target_link_options(th95-baseline PRIVATE -static -static-libgcc -static-libstdc++)
endif()
if(TH95_DIAGNOSTIC)
    target_compile_definitions(th95-baseline PRIVATE TH95_DIAGNOSTIC=1)
endif()

set(SRC
    src/main.cpp
    src/sim/replay_trace.cpp
    src/sim/replay_roundtrip.cpp
    src/formats/anm.cpp
    src/formats/bestshot.cpp
    src/formats/mission.cpp
    src/formats/music_cmt.cpp
    src/formats/config.cpp
    src/platform/window.cpp
    src/platform/renderer.cpp
    src/platform/gfx.cpp
    src/platform/audio.cpp
    src/platform/input.cpp
    src/scenes/title.cpp
    src/scenes/help.cpp
    src/scenes/scene_table.cpp
    src/scenes/level_world.cpp
    src/scenes/level_profile.cpp
    src/scenes/level_load.cpp
    src/scenes/level_update.cpp
    src/scenes/level_replay.cpp
    src/scenes/level_photo.cpp
    src/scenes/level_render.cpp
    src/scenes/mission_select.cpp
    src/scenes/music_room.cpp
    src/scenes/option.cpp
    src/scenes/startup.cpp
    ${TH95_SIM_SRC}
)

add_executable(th95 ${SRC})

target_include_directories(th95 PRIVATE src)

target_link_libraries(th95 PRIVATE th95-core
    d3d9
    dsound
    dxguid
    gdiplus
    ole32
    user32
    gdi32
    winmm
    shell32
)

if(MINGW)
    target_link_options(th95 PRIVATE -static -static-libgcc -static-libstdc++)
endif()

include(CTest)
# The in-tree tests moved out of this repository; only add the targets when the
# sources are present again so a clean checkout still configures.
if(BUILD_TESTING AND EXISTS "${CMAKE_SOURCE_DIR}/tests/anm_projection_tests.cpp")
    add_executable(th95-anm-projection-tests tests/anm_projection_tests.cpp)
    target_include_directories(th95-anm-projection-tests PRIVATE src)
    if(MINGW)
        target_link_options(th95-anm-projection-tests PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
    add_test(NAME anm-projection COMMAND th95-anm-projection-tests)
    add_test(NAME replay-lv5-3 COMMAND "${CMAKE_COMMAND}"
        "-DGAME=$<TARGET_FILE:th95>"
        "-DREPLAY=${CMAKE_SOURCE_DIR}/th95样本/全通关REPLAY/th95_ud53.rpy"
        "-DARCHIVE=${CMAKE_SOURCE_DIR}/build/th095.dat"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/replay-lv5-3"
        -P "${CMAKE_SOURCE_DIR}/tests/replay_lv5_3.cmake")
    set_tests_properties(replay-lv5-3 PROPERTIES TIMEOUT 60
        SKIP_REGULAR_EXPRESSION "Replay fixture unavailable")
    if(EXISTS "${CMAKE_SOURCE_DIR}/build/th095.dat")
        add_test(NAME replay-roundtrip COMMAND th95 --replay-roundtrip-test
            "${CMAKE_CURRENT_BINARY_DIR}/replay-roundtrip"
            "${CMAKE_SOURCE_DIR}/build/th095.dat")
        set_tests_properties(replay-roundtrip PROPERTIES TIMEOUT 60)
    endif()
    find_package(Python3 COMPONENTS Interpreter QUIET)
    set(TH95_RETAIL_BASELINES "${CMAKE_SOURCE_DIR}/build/alignment/retail-validated"
        CACHE PATH "Immutable per-scene retail replay trace fixtures")
    if(Python3_Interpreter_FOUND AND EXISTS "${TH95_RETAIL_BASELINES}/11/retail.log"
       AND EXISTS "${CMAKE_SOURCE_DIR}/th95样本/全通关REPLAY/th95_ud49.rpy"
       AND EXISTS "${CMAKE_SOURCE_DIR}/build/th095.dat")
        add_test(NAME replay-lv1-lv4-alignment COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/tools/level_replay_audit.py"
            "${CMAKE_CURRENT_BINARY_DIR}/replay-alignment"
            --game "$<TARGET_FILE:th95>"
            --archive "${CMAKE_SOURCE_DIR}/build/th095.dat"
            --replays "${CMAKE_SOURCE_DIR}/th95样本/全通关REPLAY"
            --retail-baselines "${TH95_RETAIL_BASELINES}"
            --levels 1 2 3 4)
        set_tests_properties(replay-lv1-lv4-alignment PROPERTIES TIMEOUT 120)
    endif()
    set(lv1_replay "${CMAKE_CURRENT_SOURCE_DIR}/build/replay/th95_01.rpy")
    set(lv1_archive "${CMAKE_CURRENT_SOURCE_DIR}/build/th095.dat")
    if(EXISTS "${lv1_replay}" AND EXISTS "${lv1_archive}")
        add_test(NAME replay-lv1-1 COMMAND "${CMAKE_COMMAND}"
            "-DGAME=$<TARGET_FILE:th95>"
            "-DREPLAY=${lv1_replay}"
            "-DARCHIVE=${lv1_archive}"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/replay-lv1-1"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_lv1.cmake")
        set_tests_properties(replay-lv1-1 PROPERTIES TIMEOUT 60
            SKIP_REGULAR_EXPRESSION "Replay fixture unavailable")
    else()
        message(STATUS "Skipping replay-lv1-1: the replay or archive is missing")
    endif()
    foreach(scene RANGE 1 6)
        set(community_replay "${CMAKE_CURRENT_SOURCE_DIR}/th95样本/全通关REPLAY/th95_ud1${scene}.rpy")
        if(EXISTS "${community_replay}" AND EXISTS "${lv1_archive}")
            add_test(NAME replay-lv1-community-${scene} COMMAND "${CMAKE_COMMAND}"
                "-DGAME=$<TARGET_FILE:th95>"
                "-DSCENE=${scene}"
                "-DREPLAY=${community_replay}"
                "-DARCHIVE=${lv1_archive}"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/replay-lv1-community-${scene}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/replay_lv1_community.cmake")
            set_tests_properties(replay-lv1-community-${scene} PROPERTIES TIMEOUT 60
                SKIP_REGULAR_EXPRESSION "Replay fixture unavailable")
        endif()
    endforeach()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures.cpp")
        add_executable(th95-fixtures tests/fixtures.cpp src/formats/anm.cpp
            src/formats/bestshot.cpp
            src/formats/mission.cpp src/formats/music_cmt.cpp src/formats/config.cpp
            src/platform/gfx.cpp src/platform/audio.cpp src/scenes/help.cpp
            src/scenes/level_world.cpp
            src/scenes/level_profile.cpp
            src/scenes/scene_table.cpp
            src/scenes/level_load.cpp src/scenes/level_update.cpp
            src/scenes/level_replay.cpp
            src/scenes/level_photo.cpp src/scenes/level_render.cpp
            src/scenes/mission_select.cpp src/scenes/music_room.cpp src/scenes/option.cpp
            ${TH95_SIM_SRC})
        target_include_directories(th95-fixtures PRIVATE src)
        target_link_libraries(th95-fixtures PRIVATE th95-core d3d9 dsound dxguid gdiplus gdi32 user32 ole32 winmm)
        if(MINGW)
            target_link_options(th95-fixtures PRIVATE -static -static-libgcc -static-libstdc++)
        endif()
        set(SCORE_FIXTURE_ARGS)
        if(EXISTS "${CMAKE_SOURCE_DIR}/th95/全开档/scoreth095.dat")
            configure_file("${CMAKE_SOURCE_DIR}/th95/全开档/scoreth095.dat"
                "${CMAKE_BINARY_DIR}/score-fixture-full.dat" COPYONLY)
            list(APPEND SCORE_FIXTURE_ARGS "${CMAKE_BINARY_DIR}/score-fixture-full.dat")
        endif()
        foreach(variant th095 th095c)
            if(EXISTS "${CMAKE_SOURCE_DIR}/build/${variant}.dat")
                add_test(NAME ${variant}-fixtures COMMAND th95-fixtures
                    "${CMAKE_SOURCE_DIR}/build/${variant}.dat" ${SCORE_FIXTURE_ARGS})
                set_tests_properties(${variant}-fixtures PROPERTIES TIMEOUT 30)
            endif()
        endforeach()
    else()
        message(STATUS "Skipping fixture tests: tests/fixtures.cpp is missing")
    endif()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/numeric_tests.cpp")
        add_executable(th95-numeric-tests tests/numeric_tests.cpp)
        target_include_directories(th95-numeric-tests PRIVATE src)
        add_test(NAME numeric-unit COMMAND th95-numeric-tests)
    else()
        message(STATUS "Skipping numeric tests: tests/numeric_tests.cpp is missing")
    endif()
    # Dynamic baseline: fixed input, per-frame state/layout/audio/effect hashes.
    # The JP archive is the recorded reference; the CN data differs in LV1-3..6.
    if(EXISTS "${CMAKE_SOURCE_DIR}/build/th095.dat" AND
       EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/baselines/lv1.input")
        foreach(index RANGE 0 5)
            math(EXPR number "${index} + 1")
            set(golden "${CMAKE_CURRENT_SOURCE_DIR}/tests/baselines/lv1-${number}.jsonl")
            if(NOT EXISTS "${golden}")
                message(STATUS "Skipping baseline-lv1-${number}: the golden trace is missing")
                continue()
            endif()
            add_test(NAME baseline-lv1-${number} COMMAND th95-baseline
                --archive "${CMAKE_SOURCE_DIR}/build/th095.dat"
                --mission ${index}
                --script "${CMAKE_SOURCE_DIR}/tests/baselines/lv1.input"
                --check "${golden}"
                --report "${CMAKE_BINARY_DIR}/baseline-lv1-${number}.json"
                --fail-on-unsupported)
            set_tests_properties(baseline-lv1-${number} PROPERTIES TIMEOUT 120)
        endforeach()
    else()
        message(STATUS "Skipping LV1 baselines: the archive or input script is missing")
    endif()
endif()
