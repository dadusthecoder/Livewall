cmake_minimum_required(VERSION 3.16)
project(LiveWall LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Allow output dir to be overridden from command line (-DCMAKE_RUNTIME_OUTPUT_DIRECTORY)
if(NOT CMAKE_RUNTIME_OUTPUT_DIRECTORY)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
endif()

# Ensure Release config also goes to the same place
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG   "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}")

add_executable(livewall_daemon WIN32 livewall_daemon.cpp)
target_link_libraries(livewall_daemon
    PRIVATE gdi32 gdiplus msimg32 user32 kernel32)

add_executable(livewall livewall.cpp)
target_link_libraries(livewall
    PRIVATE kernel32 user32)

# Put intermediates (obj files) in build/obj to keep things tidy
set_target_properties(livewall_daemon livewall PROPERTIES
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/obj"
)

install(TARGETS livewall_daemon livewall
    RUNTIME DESTINATION bin)