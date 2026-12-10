cmake_minimum_required(VERSION 3.24)
project(email_cleaner VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(FetchContent)

FetchContent_Declare(
  nlohmann_json
  URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(nlohmann_json)

find_package(CURL REQUIRED)

add_library(email_cleaner_core
  source/settings.cpp
  source/time_utilities.cpp
  source/text_utilities.cpp
  source/duplicate_finder.cpp
  source/verification_code_detector.cpp
  source/http_client.cpp
  source/authenticator.cpp
  source/graph_client.cpp
  source/mailbox_cleaner.cpp
)
target_include_directories(email_cleaner_core PUBLIC include)
target_link_libraries(email_cleaner_core PUBLIC nlohmann_json::nlohmann_json CURL::libcurl)
target_compile_options(email_cleaner_core PRIVATE -Wall -Wextra -Wpedantic)

add_executable(email-cleaner source/main.cpp)
target_link_libraries(email-cleaner PRIVATE email_cleaner_core)

option(EMAIL_CLEANER_BUILD_TESTS "Build unit tests" ON)
if(EMAIL_CLEANER_BUILD_TESTS)
  FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  )
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
  FetchContent_MakeAvailable(googletest)
  enable_testing()
  add_executable(email_cleaner_tests
    tests/duplicate_finder_tests.cpp
    tests/verification_code_detector_tests.cpp
    tests/settings_tests.cpp
    tests/time_utilities_tests.cpp
  )
  target_link_libraries(email_cleaner_tests PRIVATE email_cleaner_core GTest::gtest_main)
  include(GoogleTest)
  gtest_discover_tests(email_cleaner_tests)
endif()
