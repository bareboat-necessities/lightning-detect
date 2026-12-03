cmake_minimum_required(VERSION 3.16)
project(lightning-detect VERSION 0.1.0 LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "lightning-detect requires the Linux I2C and GPIO character devices")
endif()

include(CTest)
include(GNUInstallDirs)

add_library(as3935 STATIC src/as3935.cpp)
target_include_directories(as3935 PUBLIC src)
target_compile_features(as3935 PUBLIC cxx_std_20)

add_executable(lightning-detect src/main.cpp src/linux_io.cpp)
target_link_libraries(lightning-detect PRIVATE as3935)
target_compile_definitions(lightning-detect PRIVATE LIGHTNING_DETECT_VERSION="${PROJECT_VERSION}")

install(TARGETS lightning-detect RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")

if(BUILD_TESTING)
    add_executable(as3935-tests tests/as3935_tests.cpp)
    target_link_libraries(as3935-tests PRIVATE as3935)
    add_test(NAME as3935-protocol COMMAND as3935-tests)
    add_test(NAME lightning-help COMMAND lightning-detect --help)
    set_tests_properties(lightning-help PROPERTIES PASS_REGULAR_EXPRESSION "Usage: lightning-detect")
    add_test(NAME lightning-version COMMAND lightning-detect --version)
    set_tests_properties(lightning-version PROPERTIES PASS_REGULAR_EXPRESSION "lightning-detect ${PROJECT_VERSION}")
    add_test(NAME lightning-invalid-address
             COMMAND "${CMAKE_COMMAND}" "-DPROGRAM=$<TARGET_FILE:lightning-detect>"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/check_invalid_address.cmake")
endif()
