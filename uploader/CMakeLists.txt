cmake_minimum_required(VERSION 3.24)

# Backport Archive Uploader: Windows front end for the archive tools in ../tools.
project(BackportArchiveUploader VERSION 1.3.0 LANGUAGES CXX)

set(UPLOADER_VERSION_LABEL "1.3")
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

find_package(Qt6 6.4 REQUIRED COMPONENTS Core Gui Widgets Concurrent Test)

if(MSVC)
    add_compile_options(/W3 /utf-8 /permissive- /Zc:__cplusplus)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS NOMINMAX UNICODE _UNICODE)
endif()

add_library(uploadercore STATIC
    src/Archive.h src/Archive.cpp
    src/Runner.h src/Runner.cpp)
target_include_directories(uploadercore PUBLIC src)
target_compile_definitions(uploadercore PUBLIC UPLOADER_VERSION_LABEL="${UPLOADER_VERSION_LABEL}")
target_link_libraries(uploadercore PUBLIC Qt6::Core Qt6::Concurrent)

add_executable(BackportUploader WIN32
    src/main.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/LinksDialog.h src/LinksDialog.cpp
    resources/app.qrc resources/app.rc)
set_target_properties(BackportUploader PROPERTIES OUTPUT_NAME "Backport Archive Uploader")
target_link_libraries(BackportUploader PRIVATE uploadercore Qt6::Widgets)

enable_testing()
add_executable(tst_uploader tests/tst_uploader.cpp)
target_link_libraries(tst_uploader PRIVATE uploadercore Qt6::Test)
add_test(NAME tst_uploader COMMAND tst_uploader)
# The links window, clicked through against the real tools/ps4_entry.py on a throwaway list (needs Python).
add_executable(tst_links tests/tst_links.cpp src/LinksDialog.h src/LinksDialog.cpp)
target_compile_definitions(tst_links PRIVATE TOOLS_DIR="${CMAKE_SOURCE_DIR}/../tools")
target_link_libraries(tst_links PRIVATE uploadercore Qt6::Widgets Qt6::Test)
qt_import_plugins(tst_links INCLUDE Qt6::QOffscreenIntegrationPlugin)  # no windows on the screen
add_test(NAME tst_links COMMAND tst_links)
