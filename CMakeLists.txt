cmake_minimum_required(VERSION 3.10)
project(media_scanner LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 9.0)
    set(FILESYSTEM_LIB stdc++fs)
else()
    set(FILESYSTEM_LIB "")
endif()

include_directories(include)

option(ENABLE_HTTP "Собрать с поддержкой HTTP-сервера" ON)

if(ENABLE_HTTP)
    add_definitions(-DUSE_HTTPLIB)
    set(HTTPLIB_SOURCES include/httplib.h)
endif()

add_executable(media_scanner main.cpp ${HTTPLIB_SOURCES})

target_link_libraries(media_scanner PRIVATE pthread ${FILESYSTEM_LIB})

install(TARGETS media_scanner DESTINATION bin)