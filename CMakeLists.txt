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
if(APPLE AND NOT OPENSSL_ROOT_DIR AND EXISTS /opt/homebrew/opt/openssl@3)
  set(OPENSSL_ROOT_DIR /opt/homebrew/opt/openssl@3)
endif()
find_package(OpenSSL 3 REQUIRED)
find_package(Iconv REQUIRED)

# Developer OAuth clients built into the program, from local.cmake or the environment.
include(${CMAKE_SOURCE_DIR}/local.cmake OPTIONAL)
foreach(credential EMAIL_CLEANER_GOOGLE_CLIENT_ID EMAIL_CLEANER_GOOGLE_CLIENT_SECRET)
  if(NOT DEFINED ${credential} AND DEFINED ENV{${credential}})
    set(${credential} "$ENV{${credential}}")
  endif()
  if(NOT ${credential} MATCHES "^[A-Za-z0-9._-]*$")
    message(FATAL_ERROR "${credential} has unexpected characters")
  endif()
endforeach()
configure_file(source/built_in_credentials.hpp.in ${CMAKE_BINARY_DIR}/generated/email_cleaner/built_in_credentials.hpp @ONLY)

add_library(email_cleaner_core
  source/settings.cpp
  source/time_utilities.cpp
  source/text_utilities.cpp
  source/mime_parser.cpp
  source/imap_protocol.cpp
  source/imap_connection.cpp
  source/imap_mail_provider.cpp
  source/tls_transport.cpp
  source/http_client.cpp
  source/microsoft_authenticator.cpp
  source/google_authenticator.cpp
  source/provider_factory.cpp
  source/keychain.cpp
  source/secret_store.cpp
  source/gemini_content_judge.cpp
  source/body_similarity.cpp
  source/word_similarity.cpp
  source/duplicate_finder.cpp
  source/verification_code_detector.cpp
  source/move_journal.cpp
  source/message_mover.cpp
  source/ignore_list.cpp
  source/rule_engine.cpp
  source/cleanup_preview.cpp
  source/mailbox_cleaner.cpp
  source/date_windows.cpp
  source/batch_job.cpp
  source/background_service.cpp
)
target_include_directories(email_cleaner_core PUBLIC include ${CMAKE_BINARY_DIR}/generated)
target_link_libraries(email_cleaner_core PUBLIC nlohmann_json::nlohmann_json CURL::libcurl OpenSSL::SSL Iconv::Iconv)
if(APPLE)
  target_link_libraries(email_cleaner_core PUBLIC "-framework Security" "-framework CoreFoundation")
endif()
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
    tests/body_similarity_tests.cpp
    tests/word_similarity_tests.cpp
    tests/cleanup_preview_tests.cpp
    tests/date_windows_tests.cpp
    tests/batch_job_tests.cpp
    tests/ignore_list_tests.cpp
    tests/rule_engine_tests.cpp
    tests/verification_code_detector_tests.cpp
    tests/settings_tests.cpp
    tests/time_utilities_tests.cpp
    tests/mime_parser_tests.cpp
    tests/imap_protocol_tests.cpp
    tests/imap_mail_provider_tests.cpp
    tests/move_journal_tests.cpp
    tests/message_mover_tests.cpp
    tests/gemini_content_judge_tests.cpp
    tests/google_authenticator_tests.cpp
    tests/secret_store_tests.cpp
  )
  target_link_libraries(email_cleaner_tests PRIVATE email_cleaner_core GTest::gtest_main)
  include(GoogleTest)
  gtest_discover_tests(email_cleaner_tests)
endif()
