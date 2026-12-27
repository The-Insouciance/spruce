cmake_minimum_required(VERSION 3.16)
project(spruce VERSION 0.1.0 LANGUAGES C)

if(APPLE)
    # macOS platform backend (AppKit) and Metal renderer need Objective-C(++)
    enable_language(OBJC)
    enable_language(OBJCXX)
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug)
endif()

option(SPRUCE_BUILD_TESTS "Build Spruce tests" ON)
option(SPRUCE_BUILD_SHARED "Build Spruce as a shared library" OFF)
option(SPRUCE_BUILD_VK "Build the Vulkan renderer (spruce_vk; on macOS via MoltenVK)" ON)
option(SPRUCE_BUILD_WAYLAND "Build the Wayland platform backend (spruce_wayland)" ON)
option(SPRUCE_BUILD_METAL "Build the native Metal renderer (spruce_metal; macOS only)" ON)
option(SPRUCE_BUILD_MACOS "Build the macOS platform backend (spruce_macos)" ON)
option(SPRUCE_BUILD_WIN32 "Build the Win32 platform backend (spruce_win32)" ON)
option(SPRUCE_BUILD_DEMO "Build the demo application when renderer+platform are available" ON)
option(SPRUCE_DEMO_CONSOLE "Build the Windows demo with a console subsystem (visible terminal)" OFF)

find_package(Python3 COMPONENTS Interpreter REQUIRED)

set(SPRUCE_GEN_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(SPRUCE_EMBED_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_fonts.py)
set(SPRUCE_FONT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/assets/fonts)
set(SPRUCE_EMBED_H ${SPRUCE_GEN_DIR}/sp_embedded_fonts.h)
set(SPRUCE_EMBED_C ${SPRUCE_GEN_DIR}/sp_embedded_fonts.c)

add_custom_command(
    OUTPUT ${SPRUCE_EMBED_H} ${SPRUCE_EMBED_C}
    COMMAND ${Python3_EXECUTABLE} ${SPRUCE_EMBED_SCRIPT}
            ${SPRUCE_EMBED_H} ${SPRUCE_EMBED_C}
            sp__font_inter_regular=${SPRUCE_FONT_DIR}/Inter-Regular.ttf
            sp__font_inter_semibold=${SPRUCE_FONT_DIR}/Inter-SemiBold.ttf
            sp__font_jetbrains_mono=${SPRUCE_FONT_DIR}/JetBrainsMono-Regular.ttf
    DEPENDS ${SPRUCE_EMBED_SCRIPT}
            ${SPRUCE_FONT_DIR}/Inter-Regular.ttf
            ${SPRUCE_FONT_DIR}/Inter-SemiBold.ttf
            ${SPRUCE_FONT_DIR}/JetBrainsMono-Regular.ttf
    COMMENT "Embedding default fonts"
    VERBATIM
)

set(SPRUCE_CORE_SOURCES
    src/core/util.c
    src/core/draw.c
    src/core/signal.c
    src/core/node.c
    src/core/font.c
    src/core/layout.c
    src/core/paint.c
    src/core/ui.c
    src/core/widgets.c
    src/core/testing.c
    src/core/theme_system.c
    src/core/widget_label.c
    src/core/widget_button.c
    src/core/widget_checkbox.c
    src/core/widget_slider.c
    src/core/widget_textinput.c
    src/core/widget_progress.c
    src/core/widget_scroll.c
    src/core/widget_radio.c
    src/core/widget_switch.c
    src/core/widget_spinner.c
    src/core/widget_search.c
    src/core/widget_colorpicker.c
    src/core/widget_header.c
    ${SPRUCE_EMBED_C}
)

if(SPRUCE_BUILD_SHARED)
    add_library(spruce SHARED ${SPRUCE_CORE_SOURCES})
    target_compile_definitions(spruce PRIVATE SPRUCE_BUILD SPRUCE_SHARED)
else()
    add_library(spruce STATIC ${SPRUCE_CORE_SOURCES})
endif()

target_include_directories(spruce
    PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/core ${SPRUCE_GEN_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

if(NOT MSVC)
    target_compile_options(spruce PRIVATE -Wall -Wextra -Wpedantic)
    target_link_libraries(spruce PUBLIC m)
endif()
if(APPLE)
    # theme_system.c reads the OS color scheme via CoreFoundation
    find_library(FW_COREFOUNDATION CoreFoundation)
    target_link_libraries(spruce PUBLIC ${FW_COREFOUNDATION})
elseif(WIN32)
    # theme_system.c reads it from the registry
    target_link_libraries(spruce PUBLIC advapi32)
endif()

if(SPRUCE_BUILD_TESTS)
    enable_testing()
    add_executable(spruce_tests tests/test_core.c)
    target_link_libraries(spruce_tests PRIVATE spruce)
    target_include_directories(spruce_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/core)
    target_compile_definitions(spruce_tests PRIVATE SPRUCE_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    if(NOT MSVC)
        target_compile_options(spruce_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME core COMMAND spruce_tests)
endif()

# ---------------------------------------------------------------------------
# Vulkan renderer (optional, independent of the core)
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_VK)
    find_package(Vulkan QUIET)
    find_program(GLSLANG_VALIDATOR glslangValidator)
    if(Vulkan_FOUND AND TARGET Vulkan::Vulkan AND GLSLANG_VALIDATOR)
        function(spruce_compile_shader shader var out_header)
            set(src ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader})
            add_custom_command(
                OUTPUT ${out_header}
                COMMAND ${GLSLANG_VALIDATOR} -V --target-env vulkan1.0 --vn ${var} -o ${out_header} ${src}
                DEPENDS ${src}
                COMMENT "Compiling shader ${shader}"
                VERBATIM
            )
        endfunction()
        set(SPRUCE_SHADER_HEADERS
            ${SPRUCE_GEN_DIR}/spv_ui_shape_vert.h
            ${SPRUCE_GEN_DIR}/spv_ui_shape_frag.h
            ${SPRUCE_GEN_DIR}/spv_ui_text_vert.h
            ${SPRUCE_GEN_DIR}/spv_ui_text_frag.h
        )
        spruce_compile_shader(ui_shape.vert spv_ui_shape_vert ${SPRUCE_GEN_DIR}/spv_ui_shape_vert.h)
        spruce_compile_shader(ui_shape.frag spv_ui_shape_frag ${SPRUCE_GEN_DIR}/spv_ui_shape_frag.h)
        spruce_compile_shader(ui_text.vert spv_ui_text_vert ${SPRUCE_GEN_DIR}/spv_ui_text_vert.h)
        spruce_compile_shader(ui_text.frag spv_ui_text_frag ${SPRUCE_GEN_DIR}/spv_ui_text_frag.h)

        add_library(spruce_vk STATIC
            src/render/vk/vk_renderer.c
            ${SPRUCE_SHADER_HEADERS}
        )
        target_include_directories(spruce_vk
            PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
            PRIVATE ${SPRUCE_GEN_DIR}
        )
        target_link_libraries(spruce_vk PUBLIC spruce Vulkan::Vulkan)
        if(APPLE)
            # MoltenVK's loader needs the Metal/AppKit/QuartzCore/IOKit frameworks.
            find_library(FW_METAL Metal)
            find_library(FW_APPKIT AppKit)
            find_library(FW_QUARTZCORE QuartzCore)
            find_library(FW_IOKIT IOKit)
            target_link_libraries(spruce_vk PRIVATE ${FW_METAL} ${FW_APPKIT}
                ${FW_QUARTZCORE} ${FW_IOKIT})
        endif()
        if(NOT MSVC)
            target_compile_options(spruce_vk PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    else()
        message(STATUS "Spruce: Vulkan renderer disabled (Vulkan or glslangValidator not found)")
    endif()
endif()

# ---------------------------------------------------------------------------
# Metal renderer (macOS only; MSL embedded and compiled at runtime)
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_METAL AND APPLE)
    set(SPRUCE_MSL_EMBED_H ${SPRUCE_GEN_DIR}/sp_embedded_metal.h)
    set(SPRUCE_MSL_EMBED_C ${SPRUCE_GEN_DIR}/sp_embedded_metal.c)
    add_custom_command(
        OUTPUT ${SPRUCE_MSL_EMBED_H} ${SPRUCE_MSL_EMBED_C}
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_shaders.py
                ${SPRUCE_MSL_EMBED_H} ${SPRUCE_MSL_EMBED_C}
                sp_msl_ui_shape_vert=${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_shape_vert.metal
                sp_msl_ui_shape_frag=${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_shape_frag.metal
                sp_msl_ui_text_vert=${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_text_vert.metal
                sp_msl_ui_text_frag=${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_text_frag.metal
        DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/tools/embed_shaders.py
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_shape_vert.metal
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_shape_frag.metal
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_text_vert.metal
                ${CMAKE_CURRENT_SOURCE_DIR}/shaders/ui_text_frag.metal
        COMMENT "Embedding Metal shaders"
        VERBATIM
    )
    add_library(spruce_metal STATIC
        src/render/metal/metal_renderer.mm
        ${SPRUCE_MSL_EMBED_C}
    )
    target_include_directories(spruce_metal
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
        PRIVATE ${SPRUCE_GEN_DIR}
    )
    find_library(FW_METAL_QC Metal)
    find_library(FW_QC QuartzCore)
    find_library(FW_FOUNDATION Foundation)
    target_link_libraries(spruce_metal PUBLIC spruce PRIVATE ${FW_METAL_QC} ${FW_QC} ${FW_FOUNDATION})
    target_compile_options(spruce_metal PRIVATE -fobjc-arc -Wall -Wextra)
else()
    message(STATUS "Spruce: Metal renderer disabled (macOS only)")
endif()

# ---------------------------------------------------------------------------
# macOS platform backend (AppKit window/input, CAMetalLayer surface)
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_MACOS AND APPLE)
    add_library(spruce_macos STATIC
        src/platform/macos/macos_window.m
        src/platform/macos/macos_keymap.h
    )
    target_include_directories(spruce_macos
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/macos
    )
    find_library(FW_APPKIT_M AppKit)
    find_library(FW_QC_M QuartzCore)
    target_link_libraries(spruce_macos PUBLIC spruce PRIVATE ${FW_APPKIT_M} ${FW_QC_M})
    target_compile_options(spruce_macos PRIVATE -fobjc-arc -Wall -Wextra)
else()
    message(STATUS "Spruce: macOS platform backend disabled (macOS only)")
endif()

# ---------------------------------------------------------------------------
# Win32 platform backend (user32 window/input, VK_KHR_win32_surface)
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_WIN32 AND WIN32)
    add_library(spruce_win32 STATIC
        src/platform/win32/win32_window.c
        src/platform/win32/win32_keymap.h
    )
    target_include_directories(spruce_win32
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/win32
    )
    target_link_libraries(spruce_win32 PUBLIC spruce PRIVATE user32 gdi32)
    if(NOT MSVC)
        # -Wcast-function-type fires on the required FARPROC casts of
        # GetProcAddress results (runtime DPI probing); suppress just that.
        target_compile_options(spruce_win32 PRIVATE -Wall -Wextra -Wpedantic
            -Wno-cast-function-type)
    endif()
else()
    message(STATUS "Spruce: Win32 platform backend disabled (Windows only)")
endif()

# ---------------------------------------------------------------------------
# Wayland platform backend (optional, Linux)
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_WAYLAND AND NOT APPLE AND NOT WIN32)
    find_package(PkgConfig QUIET)
    find_program(WAYLAND_SCANNER wayland-scanner)
    if(PkgConfig_FOUND AND WAYLAND_SCANNER)
        pkg_check_modules(WAYLAND_CLIENT IMPORTED_TARGET wayland-client)
        pkg_check_modules(WAYLAND_CURSOR IMPORTED_TARGET wayland-cursor)
        pkg_check_modules(XKBCOMMON IMPORTED_TARGET xkbcommon)
    endif()
    if(TARGET PkgConfig::WAYLAND_CLIENT AND TARGET PkgConfig::WAYLAND_CURSOR
       AND TARGET PkgConfig::XKBCOMMON AND WAYLAND_SCANNER)
        # Vendored protocol XMLs (no system wayland-protocols package needed).
        set(SPRUCE_WL_PROTOCOLS
            xdg-shell
            viewporter
            fractional-scale-v1
            xdg-decoration-unstable-v1
        )
        foreach(PROTO ${SPRUCE_WL_PROTOCOLS})
            set(SPRUCE_PROTO_XML ${CMAKE_CURRENT_SOURCE_DIR}/third_party/protocols/${PROTO}.xml)
            set(SPRUCE_PROTO_H ${SPRUCE_GEN_DIR}/${PROTO}-client-protocol.h)
            set(SPRUCE_PROTO_C ${SPRUCE_GEN_DIR}/${PROTO}-protocol.c)
            add_custom_command(
                OUTPUT ${SPRUCE_PROTO_H} ${SPRUCE_PROTO_C}
                COMMAND ${WAYLAND_SCANNER} client-header ${SPRUCE_PROTO_XML} ${SPRUCE_PROTO_H}
                COMMAND ${WAYLAND_SCANNER} private-code ${SPRUCE_PROTO_XML} ${SPRUCE_PROTO_C}
                DEPENDS ${SPRUCE_PROTO_XML}
                COMMENT "Generating ${PROTO} protocol code"
                VERBATIM
            )
            list(APPEND SPRUCE_WL_PROTO_C ${SPRUCE_PROTO_C})
        endforeach()
        add_library(spruce_wayland STATIC
            src/platform/wayland/wayland_window.c
            ${SPRUCE_WL_PROTO_C}
        )
        target_include_directories(spruce_wayland
            PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include
            PRIVATE ${SPRUCE_GEN_DIR}
        )
        target_link_libraries(spruce_wayland
            PUBLIC spruce
            PRIVATE PkgConfig::WAYLAND_CLIENT PkgConfig::WAYLAND_CURSOR PkgConfig::XKBCOMMON m
        )
        if(NOT MSVC)
            target_compile_options(spruce_wayland PRIVATE -Wall -Wextra -Wpedantic)
        endif()
    else()
        message(STATUS "Spruce: Wayland backend disabled (wayland-client, wayland-cursor, xkbcommon or wayland-scanner not found)")
    endif()
endif()

# ---------------------------------------------------------------------------
# Application convenience layer (spruce_app): owns the window, UI context and
# renderer (native Metal on macOS, Vulkan on Wayland/Win32) plus the frame
# loop, so applications only contain UI code. Needs a renderer + platform
# backend pair; the demos are built on top of it.
# ---------------------------------------------------------------------------
if(APPLE AND TARGET spruce_metal AND TARGET spruce_macos)
    add_library(spruce_app STATIC src/app/app.c)
    target_link_libraries(spruce_app PUBLIC spruce spruce_metal spruce_macos)
elseif(WIN32 AND TARGET spruce_vk AND TARGET spruce_win32)
    add_library(spruce_app STATIC src/app/app.c)
    target_link_libraries(spruce_app PUBLIC spruce spruce_vk spruce_win32)
elseif(NOT APPLE AND NOT WIN32 AND TARGET spruce_vk AND TARGET spruce_wayland)
    add_library(spruce_app STATIC src/app/app.c)
    target_link_libraries(spruce_app PUBLIC spruce spruce_vk spruce_wayland)
else()
    message(STATUS "Spruce: app convenience layer disabled (no renderer+platform backend pair)")
endif()

if(TARGET spruce_app AND NOT MSVC)
    target_compile_options(spruce_app PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---------------------------------------------------------------------------
# Demo applications, built on the spruce_app convenience layer
# ---------------------------------------------------------------------------
if(SPRUCE_BUILD_DEMO AND TARGET spruce_app)
    add_executable(spruce_demo examples/demo.c)
    target_link_libraries(spruce_demo PRIVATE spruce_app)
    add_executable(spruce_widgets_demo examples/widgets_demo.c)
    target_link_libraries(spruce_widgets_demo PRIVATE spruce_app)
    add_executable(spruce_calculator examples/calculator.c)
    target_link_libraries(spruce_calculator PRIVATE spruce_app)
    add_executable(spruce_header_test examples/header_test.c)
    target_link_libraries(spruce_header_test PRIVATE spruce_app)
    if(WIN32 AND NOT SPRUCE_DEMO_CONSOLE)
        # GUI subsystem: no console window. spruce_app attaches to a parent
        # terminal when launched from one and surfaces fatal startup errors
        # in a message box otherwise.
        set_target_properties(spruce_demo PROPERTIES WIN32_EXECUTABLE TRUE)
        set_target_properties(spruce_widgets_demo PROPERTIES WIN32_EXECUTABLE TRUE)
        set_target_properties(spruce_calculator PROPERTIES WIN32_EXECUTABLE TRUE)
        set_target_properties(spruce_header_test PROPERTIES WIN32_EXECUTABLE TRUE)
    endif()
    if(NOT MSVC)
        target_compile_options(spruce_demo PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(spruce_widgets_demo PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(spruce_calculator PRIVATE -Wall -Wextra -Wpedantic)
        target_compile_options(spruce_header_test PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

# ---------------------------------------------------------------------------
# Render-parity tooling: golden dump (Vulkan) + macOS parity test (Metal)
# ---------------------------------------------------------------------------
if(TARGET spruce_vk)
    add_executable(spruce_golden examples/golden_dump.c)
    target_include_directories(spruce_golden PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(spruce_golden PRIVATE spruce spruce_vk)
    if(NOT MSVC)
        target_compile_options(spruce_golden PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(APPLE AND TARGET spruce_metal)
    add_executable(spruce_parity tests/test_metal_parity.mm)
    target_include_directories(spruce_parity PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(spruce_parity PRIVATE spruce_metal)
    find_library(FW_FOUNDATION_P Foundation)
    target_link_libraries(spruce_parity PRIVATE ${FW_FOUNDATION_P})
    target_compile_options(spruce_parity PRIVATE -fobjc-arc -Wall -Wextra)
    if(TARGET spruce_vk)
        target_compile_definitions(spruce_parity PRIVATE SPRUCE_PARITY_WITH_VK)
        target_link_libraries(spruce_parity PRIVATE spruce_vk)
    endif()
    if(SPRUCE_BUILD_TESTS)
        add_test(NAME metal_parity COMMAND spruce_parity)
    endif()
endif()

if(APPLE AND TARGET spruce_app AND SPRUCE_BUILD_TESTS)
    add_executable(spruce_macos_runtime tests/test_macos_runtime.m)
    target_link_libraries(spruce_macos_runtime PRIVATE spruce_app)
    target_compile_options(spruce_macos_runtime PRIVATE -fobjc-arc -Wall -Wextra)
    add_test(NAME macos_runtime COMMAND spruce_macos_runtime)
    set_tests_properties(macos_runtime PROPERTIES TIMEOUT 15)
endif()
