cmake_minimum_required(VERSION 3.22)
project(overflow VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

function(overflow_apply_warnings target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE /W4 /permissive-)
        target_compile_definitions(${target_name} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${target_name} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic>
            $<$<COMPILE_LANGUAGE:C>:-Wall -Wextra -Wpedantic>
        )
    endif()
endfunction()

include(FetchContent)

FetchContent_Declare(
    sqlite3_amalgamation
    URL https://www.sqlite.org/2025/sqlite-amalgamation-3490100.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(sqlite3_amalgamation)

add_library(sqlite3_lib STATIC
    ${sqlite3_amalgamation_SOURCE_DIR}/sqlite3.c
)
target_include_directories(sqlite3_lib PUBLIC ${sqlite3_amalgamation_SOURCE_DIR})
set_target_properties(sqlite3_lib PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_compile_definitions(sqlite3_lib PUBLIC
    SQLITE_THREADSAFE=1
    SQLITE_ENABLE_FTS5
    SQLITE_ENABLE_JSON1
)
if(MSVC)
    target_compile_options(sqlite3_lib PRIVATE /w)
else()
    target_compile_options(sqlite3_lib PRIVATE -w)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(sqlite3_lib PUBLIC dl pthread m)
endif()

set(OVERFLOW_CORE_SOURCES
    core/src/physiology.cpp
    core/src/surge_generator.cpp
    core/src/grid.cpp
    core/src/astar.cpp
    core/src/hungarian.cpp
    core/src/sql_logger.cpp
    core/src/simulation.cpp
    core/src/c_api.cpp
)

add_library(overflow_core STATIC ${OVERFLOW_CORE_SOURCES})
target_include_directories(overflow_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)
target_link_libraries(overflow_core PUBLIC sqlite3_lib)
set_target_properties(overflow_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
overflow_apply_warnings(overflow_core)

add_library(overflow_core_shared SHARED ${OVERFLOW_CORE_SOURCES})
target_include_directories(overflow_core_shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/core/include)
target_link_libraries(overflow_core_shared PUBLIC sqlite3_lib)
target_compile_definitions(overflow_core_shared PRIVATE OVERFLOW_CORE_EXPORTS)
set_target_properties(overflow_core_shared PROPERTIES
    OUTPUT_NAME overflow_core
    ARCHIVE_OUTPUT_NAME overflow_core_shared_imp
    WINDOWS_EXPORT_ALL_SYMBOLS OFF
)
overflow_apply_warnings(overflow_core_shared)

add_executable(overflow-bench core/src/bench_main.cpp)
target_link_libraries(overflow-bench PRIVATE overflow_core)
overflow_apply_warnings(overflow-bench)

enable_testing()

macro(overflow_add_test test_name test_source link_target)
    add_executable(${test_name} ${test_source})
    target_link_libraries(${test_name} PRIVATE ${link_target})
    overflow_apply_warnings(${test_name})
    add_test(NAME ${test_name} COMMAND ${test_name})
endmacro()

overflow_add_test(overflow_sqlite_smoke_tests core/tests/test_sqlite_smoke.cpp sqlite3_lib)
overflow_add_test(overflow_rk4_physiology_tests core/tests/test_rk4_physiology.cpp overflow_core)
overflow_add_test(overflow_nhpp_surge_tests core/tests/test_nhpp_surge.cpp overflow_core)
overflow_add_test(overflow_grid_astar_tests core/tests/test_grid_astar.cpp overflow_core)
overflow_add_test(overflow_hungarian_tests core/tests/test_hungarian.cpp overflow_core)
overflow_add_test(overflow_autopilot_sql_tests core/tests/test_autopilot_sql.cpp overflow_core)
overflow_add_test(overflow_c_api_tests core/tests/test_c_api.cpp overflow_core)
