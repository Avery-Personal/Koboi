cmake_minimum_required(VERSION 3.7.2)

project(KoboiC)

set(CMAKE_C_STANDARD 23)
set(CMAKE_C_STANDARD_REQUIRED ON)

include_directories(
    ${CMAKE_SOURCE_DIR}
    ${CMAKE_SOURCE_DIR}/compiler/bootstrap
)

file(GLOB_RECURSE COMPILER_SOURCES CONFIGURE_DEPENDS
    compiler/bootstrap/*.c
)

add_library(KoboiC STATIC
    ${COMPILER_SOURCES}
)

add_executable(Koboi
    compiler/bootstrap/CLI/Koboi.c
)

target_link_libraries(Koboi
    KoboiC
)

if (CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_definitions(Koboi PRIVATE DEBUG)
endif()

set_target_properties(Koboi PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/build
)
