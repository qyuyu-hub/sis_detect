cmake_minimum_required(VERSION 3.21)

project(sis_eval VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MINGW)
    get_filename_component(SIS_EVAL_MINGW_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    # The GCC driver otherwise prefers x86_64-w64-mingw32/bin/as.exe, whose
    # directory does not contain libwinpthread-1.dll in this toolchain layout.
    add_compile_options("-B${SIS_EVAL_MINGW_BIN_DIR}")
    add_link_options("-B${SIS_EVAL_MINGW_BIN_DIR}")
endif()

find_package(ZLIB QUIET)
if(NOT ZLIB_FOUND)
    get_filename_component(SIS_EVAL_COMPILER_BIN_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)
    get_filename_component(SIS_EVAL_COMPILER_PREFIX "${SIS_EVAL_COMPILER_BIN_DIR}" DIRECTORY)
    find_path(ZLIB_INCLUDE_DIR zlib.h
              HINTS "${SIS_EVAL_COMPILER_PREFIX}/x86_64-w64-mingw32/include" "${SIS_EVAL_COMPILER_PREFIX}/include")
    find_library(ZLIB_LIBRARY NAMES zlib libz
                 HINTS "${SIS_EVAL_COMPILER_PREFIX}/x86_64-w64-mingw32/lib" "${SIS_EVAL_COMPILER_PREFIX}/lib")
    if(NOT ZLIB_INCLUDE_DIR OR NOT ZLIB_LIBRARY)
        message(FATAL_ERROR "zlib was not found; set ZLIB_INCLUDE_DIR and ZLIB_LIBRARY")
    endif()
    add_library(ZLIB::ZLIB UNKNOWN IMPORTED)
    set_target_properties(ZLIB::ZLIB PROPERTIES
                          IMPORTED_LOCATION "${ZLIB_LIBRARY}"
                          INTERFACE_INCLUDE_DIRECTORIES "${ZLIB_INCLUDE_DIR}")
endif()

add_library(sis_eval_core STATIC
    src/app/batch.cpp
    src/app/module1.cpp
    src/app/module2.cpp
    src/app/module3.cpp
    src/app/spp_stage.cpp
    src/config/config.cpp
    src/config/yaml.cpp
    src/core/coordinates.cpp
    src/core/file_util.cpp
    src/core/json.cpp
    src/core/logger.cpp
    src/core/time.cpp
    src/ephemeris/bds_orbit.cpp
    src/ephemeris/rinex_nav.cpp
    src/ephemeris/sp3.cpp
    src/observation/rinex_obs.cpp
    src/analysis/anomaly.cpp
    src/station/station.cpp
    src/station/spp.cpp
    src/data/catalog.cpp
    src/data/downloader.cpp
    src/data/manifest.cpp
    src/net/ftp_client.cpp
    src/net/http_client.cpp
)

target_include_directories(sis_eval_core
    PUBLIC include
    PRIVATE src
)

target_link_libraries(sis_eval_core
    PUBLIC ZLIB::ZLIB
)

if(WIN32)
    target_link_libraries(sis_eval_core PUBLIC winhttp wininet)
    target_compile_definitions(sis_eval_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
endif()

if(MSVC)
    target_compile_options(sis_eval_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(sis_eval_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(sis-eval src/main.cpp)
target_link_libraries(sis-eval PRIVATE sis_eval_core)

enable_testing()

add_executable(sis_eval_tests
    tests/test_main.cpp
    tests/test_time.cpp
    tests/test_config.cpp
    tests/test_coordinates.cpp
    tests/test_catalog.cpp
    tests/test_ephemeris.cpp
    tests/test_integration_module1.cpp
    tests/test_integration_module2.cpp
    tests/test_station.cpp
    tests/test_integration_module3.cpp
    tests/test_anomaly.cpp
    tests/test_batch.cpp
    tests/test_spp.cpp
)
target_include_directories(sis_eval_tests PRIVATE include tests)
target_link_libraries(sis_eval_tests PRIVATE sis_eval_core)

if(MSVC)
    target_compile_options(sis_eval_tests PRIVATE /W4 /permissive-)
else()
    target_compile_options(sis_eval_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(MINGW)
    foreach(_target sis-eval sis_eval_tests)
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${SIS_EVAL_MINGW_BIN_DIR}/libgcc_s_seh-1.dll"
                    "$<TARGET_FILE_DIR:${_target}>"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${SIS_EVAL_MINGW_BIN_DIR}/libstdc++-6.dll"
                    "$<TARGET_FILE_DIR:${_target}>"
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${SIS_EVAL_MINGW_BIN_DIR}/libwinpthread-1.dll"
                    "$<TARGET_FILE_DIR:${_target}>")
    endforeach()
endif()

add_test(NAME sis_eval_unit_and_local_integration COMMAND sis_eval_tests)
set_tests_properties(sis_eval_unit_and_local_integration PROPERTIES WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}")










