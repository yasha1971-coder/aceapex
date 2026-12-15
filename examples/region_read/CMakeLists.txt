# region_read against an installed aceapex: cmake -S . -B build -DCMAKE_PREFIX_PATH=<prefix> && cmake --build build
cmake_minimum_required(VERSION 3.14)
project(aceapex_region_read C)
find_package(aceapex CONFIG REQUIRED)
add_executable(region_read region_read.c)
target_link_libraries(region_read PRIVATE aceapex::aceapex)
