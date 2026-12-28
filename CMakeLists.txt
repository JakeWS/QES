cmake_minimum_required(VERSION 3.25)
project(qes VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(qes_core STATIC
    src/catalog.cc
    src/console.cc
    src/installer.cc
    src/project_files.cc
    src/subprocess.cc
    src/versions.cc
)

find_package(Threads REQUIRED)
target_include_directories(qes_core PUBLIC src)
target_link_libraries(qes_core PUBLIC Threads::Threads)

add_executable(qes src/main.cc)
target_link_libraries(qes PRIVATE qes_core)
if(WIN32)
    target_sources(qes PRIVATE src/qes.rc)
    set_source_files_properties(src/qes.rc PROPERTIES OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/src/icons/qes.ico")
endif()

if(MSVC)
    target_compile_options(qes_core PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:/W4;/WX;/permissive-;/utf-8>")
else()
    target_compile_options(qes_core PUBLIC "$<$<COMPILE_LANGUAGE:CXX>:-Wall;-Wextra;-Wpedantic>")
endif()

# `ctest --test-dir build -C Release --output-on-failure`
enable_testing()
add_executable(qes_tests tests/qes_test.cc)
target_link_libraries(qes_tests PRIVATE qes_core)
add_test(NAME offline COMMAND qes_tests)
add_test(NAME online COMMAND qes_tests --online)
add_test(NAME menu COMMAND ${CMAKE_COMMAND} -DQES=$<TARGET_FILE:qes> -P ${CMAKE_SOURCE_DIR}/tests/menu_test.cmake)
