cmake_minimum_required(VERSION 3.16)

project(cpp_banking_management_system VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)

add_library(banking_core
    src/banking_system.cpp
)
target_include_directories(banking_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(banking_core PUBLIC cxx_std_17)

add_executable(banking-system src/main.cpp)
target_link_libraries(banking-system PRIVATE banking_core)

if(MSVC)
    target_compile_options(banking_core PRIVATE /W4 /permissive-)
    target_compile_options(banking-system PRIVATE /W4 /permissive-)
else()
    target_compile_options(banking_core PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(banking-system PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
    add_executable(banking-tests tests/banking_tests.cpp)
    target_link_libraries(banking-tests PRIVATE banking_core)

    if(MSVC)
        target_compile_options(banking-tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(banking-tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()

    add_test(NAME banking-unit COMMAND banking-tests)
    add_test(
        NAME banking-customer-viewing-cli
        COMMAND ${CMAKE_COMMAND}
            -DPROGRAM=$<TARGET_FILE:banking-system>
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/customer_viewing_cli_test.cmake
    )
endif()
