cmake_minimum_required(VERSION 3.5.0)
project(nxdeck_native)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(nxhost SHARED
    napi_init.cpp
    nx_host.cpp
)

target_include_directories(nxhost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

find_library(napi-lib ace_napi.z)
find_library(hilog-lib hilog_ndk.z)
find_library(window-lib native_window)
find_library(dl-lib dl)

target_link_libraries(nxhost PUBLIC
    ${napi-lib}
    ${hilog-lib}
    ${window-lib}
    ${dl-lib}
)
