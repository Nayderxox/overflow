cmake_minimum_required(VERSION 3.22)
project(overflow VERSION 0.1.0 LANGUAGES C CXX)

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

enable_testing()

add_executable(overflow_sqlite_smoke_tests
    core/tests/test_sqlite_smoke.cpp
)
target_link_libraries(overflow_sqlite_smoke_tests PRIVATE sqlite3_lib)
overflow_apply_warnings(overflow_sqlite_smoke_tests)
add_test(NAME overflow_sqlite_smoke_tests COMMAND overflow_sqlite_smoke_tests)
