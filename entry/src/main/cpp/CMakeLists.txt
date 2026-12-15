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

add_library(nxengine SHARED
    nx_demo_engine.cpp
)

target_include_directories(nxengine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(nxengine PUBLIC
    ${hilog-lib}
)

find_library(vulkan-lib vulkan)

add_library(nxvkengine SHARED
    nx_vk_engine.cpp
)

target_include_directories(nxvkengine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(nxvkengine PUBLIC
    ${vulkan-lib}
    ${window-lib}
    ${hilog-lib}
)

# Same-ISA guest test module (self-authored, no game code).
add_library(nxguesttest SHARED
    guest/guest_module.c
)
set_target_properties(nxguesttest PROPERTIES C_VISIBILITY_PRESET default)

# AOT carrier engine: loads the guest module with 16 KB segments, W^X,
# RELA relocation and a musl TLS probe. Renders nothing.
add_library(nxnaotengine SHARED
    nx_aot_engine.cpp
    nx_aot/elf_loader.cpp
    nx_aot/hle_table.cpp
)

# Embed the guest test module so aottest never reads a .so from the HAP.
add_custom_command(
    OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/guest_module_blob.h
    COMMAND ${CMAKE_COMMAND}
        -DINPUT=$<TARGET_FILE:nxguesttest>
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/guest_module_blob.h
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_binary.cmake
    DEPENDS nxguesttest
    COMMENT "Embedding guest test module"
)
add_custom_target(nxguest_blob DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/guest_module_blob.h)
add_dependencies(nxnaotengine nxguest_blob)

target_include_directories(nxnaotengine PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})

target_link_libraries(nxnaotengine PUBLIC
    ${hilog-lib}
    ${dl-lib}
)
