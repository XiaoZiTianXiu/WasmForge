cmake_minimum_required(VERSION 3.16)
project(WasmForgeVulkanLayer C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(VK_LAYER_WASMFORGE_domestic SHARED
    src/wasmforge_vk_layer.c
)
target_include_directories(VK_LAYER_WASMFORGE_domestic PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
if(UNIX)
    target_compile_options(VK_LAYER_WASMFORGE_domestic PRIVATE -Wall -Wextra -Werror -fvisibility=hidden)
    target_link_libraries(VK_LAYER_WASMFORGE_domestic PRIVATE pthread)
elseif(MSVC)
    target_compile_options(VK_LAYER_WASMFORGE_domestic PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
endif()

set_target_properties(VK_LAYER_WASMFORGE_domestic PROPERTIES
    OUTPUT_NAME "VK_LAYER_WASMFORGE_domestic"
    PREFIX "lib"
)
if(WIN32)
    set_target_properties(VK_LAYER_WASMFORGE_domestic PROPERTIES
        PREFIX ""
        WINDOWS_EXPORT_ALL_SYMBOLS OFF
    )
endif()

enable_testing()
add_executable(test_layer_mock_icd
    tests/test_layer_mock_icd.c
)
target_include_directories(test_layer_mock_icd PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_link_libraries(test_layer_mock_icd PRIVATE VK_LAYER_WASMFORGE_domestic)
if(UNIX)
    target_compile_options(test_layer_mock_icd PRIVATE -Wall -Wextra -Werror)
elseif(MSVC)
    target_compile_options(test_layer_mock_icd PRIVATE /W4 /D_CRT_SECURE_NO_WARNINGS)
endif()

add_test(NAME vulkan_layer_mock_icd COMMAND test_layer_mock_icd)
