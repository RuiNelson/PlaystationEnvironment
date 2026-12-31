cmake_minimum_required(VERSION 3.24)
project(Triangle LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(../.. PlaystationEnvironment)

add_executable(triangle main.cpp)
target_link_libraries(triangle PRIVATE PlaystationEnvironment::PlaystationEnvironment)
