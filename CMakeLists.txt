cmake_minimum_required(VERSION 3.20)

# Single version source: parse `kEngineVersion` from src/version.hpp.
set(NESOLAGUS_VERSION_FILE "${CMAKE_CURRENT_SOURCE_DIR}/src/version.hpp")
file(STRINGS "${NESOLAGUS_VERSION_FILE}" NESOLAGUS_VERSION_LINE
     REGEX "kEngineVersion[ \t]*=[ \t]*\"[^\"]+\"")
string(REGEX REPLACE ".*kEngineVersion[ \t]*=[ \t]*\"([^\"]+)\".*" "\\1"
       NESOLAGUS_VERSION "${NESOLAGUS_VERSION_LINE}")
if(NESOLAGUS_VERSION STREQUAL "" OR NOT NESOLAGUS_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
  message(FATAL_ERROR
    "Could not parse kEngineVersion from ${NESOLAGUS_VERSION_FILE}")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${NESOLAGUS_VERSION_FILE})

project(Nesolagus VERSION ${NESOLAGUS_VERSION} LANGUAGES CXX)
message(STATUS "Nesolagus version ${PROJECT_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

option(NESOLAGUS_BUILD_TESTS "Build the test suite" ON)
option(NESOLAGUS_SANITIZE "Enable AddressSanitizer and UndefinedBehaviorSanitizer (GCC/Clang)" OFF)

add_library(nesolagus_warnings INTERFACE)
if(MSVC)
  target_compile_options(nesolagus_warnings INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(nesolagus_warnings INTERFACE -Wall -Wextra -Wpedantic -Wshadow)
endif()

if(NESOLAGUS_SANITIZE AND NOT MSVC)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

find_package(Threads REQUIRED)

# Embed the hand-curated opening book (data/book.txt) as a raw string header.
# Re-running CMake is triggered automatically when the book changes.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/data/book.txt NESOLAGUS_BOOK_TEXT)
configure_file(
  ${CMAKE_CURRENT_SOURCE_DIR}/src/book_data.hpp.in
  ${CMAKE_CURRENT_BINARY_DIR}/generated/book_data.hpp
  @ONLY
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/data/book.txt
)

add_library(nesolagus_core STATIC
  src/board.cpp
  src/book.cpp
  src/eval.cpp
  src/movegen.cpp
  src/search.cpp
  src/select.cpp
  src/time.cpp
  src/uci.cpp
)
target_include_directories(nesolagus_core
  PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
  PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated
)
target_link_libraries(nesolagus_core PUBLIC nesolagus_warnings Threads::Threads)

add_executable(nesolagus src/main.cpp)
target_link_libraries(nesolagus PRIVATE nesolagus_core)

if(NESOLAGUS_BUILD_TESTS)
  enable_testing()

  add_library(nesolagus_test_main STATIC tests/test_main.cpp)
  target_include_directories(nesolagus_test_main PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(nesolagus_test_main PUBLIC nesolagus_warnings)

  function(nesolagus_add_test name source)
    add_executable(${name} ${source})
    target_link_libraries(${name} PRIVATE nesolagus_core nesolagus_test_main)
    add_test(NAME ${name} COMMAND ${name})
  endfunction()

  nesolagus_add_test(test_board tests/test_board.cpp)
  nesolagus_add_test(perft tests/perft.cpp)
  nesolagus_add_test(test_search tests/test_search.cpp)
  nesolagus_add_test(test_select tests/test_select.cpp)
  nesolagus_add_test(test_book tests/test_book.cpp)
  nesolagus_add_test(test_uci tests/test_uci.cpp)

  # Development-only helper used by tools/differential.py. Not shipped.
  add_executable(nesolagus_dump tools/dump_moves.cpp)
  target_link_libraries(nesolagus_dump PRIVATE nesolagus_core)

  find_package(Python3 COMPONENTS Interpreter QUIET)
  if(Python3_Interpreter_FOUND)
    add_test(
      NAME uci_handshake
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/uci_client.py $<TARGET_FILE:nesolagus>
    )
    add_test(
      NAME tool_unit_tests
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_tools.py
    )
    add_test(
      NAME differential
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/differential.py $<TARGET_FILE:nesolagus_dump> --quick
    )
    set_tests_properties(differential PROPERTIES SKIP_RETURN_CODE 77)
  endif()
endif()
