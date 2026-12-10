cmake_minimum_required(VERSION 3.16)

project(LibreComHub VERSION 0.1.0 LANGUAGES CXX)

add_executable(librecom-hub src/main.cpp)
set_target_properties(librecom-hub PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
)
target_compile_definitions(librecom-hub PRIVATE LIBRECOM_HUB_VERSION="${PROJECT_VERSION}")

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
    target_compile_options(librecom-hub PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(NAME hub-version COMMAND librecom-hub --version)
    add_test(NAME hub-hello COMMAND librecom-hub --hello)
    set_tests_properties(hub-hello PROPERTIES
        PASS_REGULAR_EXPRESSION "^Hello from LibreCom Hub ${PROJECT_VERSION}"
    )
endif()
