cmake_minimum_required(VERSION 3.24)

project(zGUI VERSION 0.1.0 LANGUAGES CXX)

option(ZGUI_BUILD_EXAMPLES "Build zGUI examples" ON)
option(ZGUI_BUILD_TESTS "Build zGUI tests" ON)
option(ZGUI_ENABLE_VALIDATION "Enable Vulkan validation layers when available" OFF)
option(ZGUI_BUILD_DEMOS "Build larger demo applications" ON)
option(ZGUI_ENABLE_FREETYPE "Enable FreeType font rasterization backend when available" ON)
option(ZGUI_ENABLE_HARFBUZZ "Enable HarfBuzz text shaping backend when available" ON)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Vulkan REQUIRED)
find_package(glfw3 REQUIRED)
if(ZGUI_ENABLE_FREETYPE)
    find_package(Freetype QUIET)
endif()
if(ZGUI_ENABLE_HARFBUZZ)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(HARFBUZZ QUIET IMPORTED_TARGET harfbuzz)
    endif()
endif()

set(ZGUI_SHADER_SOURCES
    shaders/solid.vert
    shaders/solid.frag
)

set(ZGUI_SHADER_OUTPUTS)
foreach(shader ${ZGUI_SHADER_SOURCES})
    get_filename_component(shader_name "${shader}" NAME)
    set(shader_output "${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader_name}.spv")
    add_custom_command(
        OUTPUT "${shader_output}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        COMMAND "${Vulkan_GLSLC_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/${shader}" -o "${shader_output}"
        DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/${shader}"
        COMMENT "Compiling ${shader}"
        VERBATIM
    )
    list(APPEND ZGUI_SHADER_OUTPUTS "${shader_output}")
endforeach()

add_custom_target(zgui_shaders DEPENDS ${ZGUI_SHADER_OUTPUTS})

add_library(zgui
    src/application.cpp
    src/core/ids.cpp
    src/core/input.cpp
    src/core/layout.cpp
    src/core/style.cpp
    src/core/ui.cpp
    src/data/data.cpp
    src/text/text.cpp
    src/widgets/widgets.cpp
    src/backend/vulkan_glfw_backend.cpp
)

add_library(zgui::zgui ALIAS zgui)

target_include_directories(zgui
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_link_libraries(zgui PRIVATE Vulkan::Vulkan glfw)
if(ZGUI_ENABLE_FREETYPE AND Freetype_FOUND)
    target_link_libraries(zgui PRIVATE Freetype::Freetype)
endif()
if(ZGUI_ENABLE_HARFBUZZ AND HARFBUZZ_FOUND)
    target_link_libraries(zgui PRIVATE PkgConfig::HARFBUZZ)
endif()

target_compile_definitions(zgui
    PRIVATE
        ZGUI_ENABLE_VALIDATION=$<BOOL:${ZGUI_ENABLE_VALIDATION}>
        ZGUI_HAS_FREETYPE=$<BOOL:${Freetype_FOUND}>
        ZGUI_HAS_HARFBUZZ=$<BOOL:${HARFBUZZ_FOUND}>
        ZGUI_SHADER_DIR="${CMAKE_CURRENT_BINARY_DIR}/shaders"
)

add_dependencies(zgui zgui_shaders)

if(MSVC)
    target_compile_options(zgui PRIVATE /W4 /permissive-)
else()
    target_compile_options(zgui PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(ZGUI_BUILD_EXAMPLES)
    add_executable(zgui_widget_gallery examples/widget_gallery.cpp)
    target_link_libraries(zgui_widget_gallery PRIVATE zgui::zgui)

    add_executable(zgui_backend_smoke examples/backend_smoke.cpp)
    target_link_libraries(zgui_backend_smoke PRIVATE zgui::zgui)

    add_executable(zgui_font_atlas_smoke examples/font_atlas_smoke.cpp)
    target_link_libraries(zgui_font_atlas_smoke PRIVATE zgui::zgui)

    if(ZGUI_BUILD_DEMOS)
        add_executable(zgui_database_demo examples/database_demo.cpp)
        target_link_libraries(zgui_database_demo PRIVATE zgui::zgui)
    endif()
endif()

if(ZGUI_BUILD_TESTS)
    enable_testing()
    add_executable(zgui_tests
        tests/test_main.cpp
        tests/layout_tests.cpp
        tests/id_tests.cpp
        tests/data_tests.cpp
        tests/input_tests.cpp
        tests/ui_tests.cpp
        tests/text_tests.cpp
    )
    target_link_libraries(zgui_tests PRIVATE zgui::zgui)
    add_test(NAME zgui_tests COMMAND zgui_tests)
endif()
