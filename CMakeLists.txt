# File: CMakeLists.txt
cmake_minimum_required(VERSION 3.22)
project(SpaceEngine VERSION 3.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SPACE_ENGINE_ENABLE_IMGUI_DEBUG "Compile optional Dear ImGui internal debug overlay" ON)
option(SPACE_ENGINE_ENABLE_ASAN "Enable AddressSanitizer (and UBSan on GCC/Clang)" OFF)

find_package(OpenGL REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network OpenGL OpenGLWidgets Svg)

# ==============================================================================
# 1. Pure C++20 Standalone Runtime Library (ZERO Qt / ImGui / Editor dependency)
# ==============================================================================
set(RUNTIME_SOURCES
    src/Audio/AudioPipeline.cpp
    src/Camera/EditorCamera.cpp
    src/Graphics/ShadowMap.cpp
    src/Graphics/ShadowRenderer.cpp
    src/Graphics/SceneRenderer.cpp
    src/Physics/PhysicsWorld.cpp
    src/Project/ProjectManager.cpp
    src/Scripting/ScriptManager.cpp
    src/Networking/NetworkEngine.cpp
)

add_library(space_runtime SHARED
    ${RUNTIME_SOURCES}
    src/Runtime/SpaceRuntimeCAPI.cpp
)

target_compile_definitions(space_runtime
    PRIVATE
        SPACE_RUNTIME_EXPORTS
        SPACE_SCRIPT_API_EXPORTS
        $<$<BOOL:${WIN32}>:NOMINMAX>
        $<$<BOOL:${WIN32}>:WIN32_LEAN_AND_MEAN>
)

target_include_directories(space_runtime
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Engine
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(space_runtime SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/libs
)

target_link_libraries(space_runtime
    PRIVATE
        OpenGL::GL
        $<$<BOOL:${WIN32}>:ws2_32>
        $<$<NOT:$<BOOL:${WIN32}>>:${CMAKE_DL_LIBS}>
)

if(MSVC)
    target_compile_options(space_runtime PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(space_runtime PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()

# ==============================================================================
# 2. Pure C++ Core Shared Library with C ABI (Editor Core + Optional ImGui Debug)
# ==============================================================================
set(CORE_SOURCES
    ${RUNTIME_SOURCES}
    src/Project/CppProjectBuilder.cpp
    src/Core/EngineSession.cpp
)

if(SPACE_ENGINE_ENABLE_IMGUI_DEBUG)
    set(IMGUI_DIR ${CMAKE_CURRENT_SOURCE_DIR}/libs/imgui)
    add_library(imgui_debug_overlay STATIC
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
    )
    set_target_properties(imgui_debug_overlay PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_include_directories(imgui_debug_overlay SYSTEM PUBLIC
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
    )
    if(MSVC)
        target_compile_options(imgui_debug_overlay PRIVATE /utf-8)
    endif()
endif()

add_library(space_engine_core SHARED ${CORE_SOURCES})

target_compile_definitions(space_engine_core
    PRIVATE
        SPACE_ENGINE_CORE_EXPORTS
        SPACE_SCRIPT_API_EXPORTS
        $<$<BOOL:${SPACE_ENGINE_ENABLE_IMGUI_DEBUG}>:SPACE_ENGINE_ENABLE_IMGUI_DEBUG>
        $<$<BOOL:${WIN32}>:NOMINMAX>
        $<$<BOOL:${WIN32}>:WIN32_LEAN_AND_MEAN>
)

target_include_directories(space_engine_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/Engine
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_include_directories(space_engine_core SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/libs
)

target_link_libraries(space_engine_core
    PRIVATE
        OpenGL::GL
        $<$<BOOL:${WIN32}>:ws2_32>
        $<$<BOOL:${SPACE_ENGINE_ENABLE_IMGUI_DEBUG}>:imgui_debug_overlay>
        $<$<NOT:$<BOOL:${WIN32}>>:${CMAKE_DL_LIBS}>
)

if(MSVC)
    target_compile_options(space_engine_core PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(space_engine_core PRIVATE -Wall -Wextra -fvisibility=hidden)
endif()

# ==============================================================================
# 2. Native Qt 6 Widgets Studio Frontend (Deep Black UI + Project Hub)
# ==============================================================================
set(STUDIO_UI_SOURCES
    src/main.cpp
    src/Web/LocalWebServer.cpp
    src/Web/LocalWebServer.hpp
    src/UI/DeepBlackTheme.cpp
    src/UI/StudioIcons.cpp
    src/UI/TemplateCardWidget.cpp
    src/UI/ProjectHubWidget.cpp
    src/UI/ViewportWidget.cpp
    src/UI/WebViewportWidget.cpp
    src/UI/WebStudioWidget.cpp
    src/UI/ExplorerWidget.cpp
    src/UI/PropertiesWidget.cpp
    src/UI/EditorWidget.cpp
    src/UI/MainWindow.cpp
    src/UI/DeepBlackTheme.hpp
    src/UI/StudioIcons.hpp
    src/UI/TemplateCardWidget.hpp
    src/UI/ProjectHubWidget.hpp
    src/UI/ViewportWidget.hpp
    src/UI/WebViewportWidget.hpp
    src/UI/WebStudioWidget.hpp
    src/UI/ExplorerWidget.hpp
    src/UI/PropertiesWidget.hpp
    src/UI/EditorWidget.hpp
    src/UI/MainWindow.hpp
)

add_executable(SpaceEngine ${STUDIO_UI_SOURCES})
set_target_properties(SpaceEngine PROPERTIES AUTOMOC ON)

target_include_directories(SpaceEngine PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    target_include_directories(SpaceEngine SYSTEM PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/webview2/include
    )
endif()

target_link_libraries(SpaceEngine PRIVATE
    space_engine_core
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    Qt6::OpenGL
    Qt6::OpenGLWidgets
    Qt6::Svg
    $<$<BOOL:${WIN32}>:dwmapi>
    $<$<BOOL:${WIN32}>:${CMAKE_CURRENT_SOURCE_DIR}/libs/webview2/lib/x64/WebView2LoaderStatic.lib>
    $<$<BOOL:${WIN32}>:ole32>
    $<$<BOOL:${WIN32}>:shlwapi>
    $<$<BOOL:${WIN32}>:version>
)

if(MSVC)
    target_compile_options(SpaceEngine PRIVATE /W4 /utf-8 /permissive-)
    set_target_properties(SpaceEngine PROPERTIES WIN32_EXECUTABLE $<IF:$<CONFIG:Debug>,FALSE,FALSE>)
else()
    target_compile_options(SpaceEngine PRIVATE -Wall -Wextra)
endif()

# ==============================================================================
# 3. Standalone Headless C ABI CLI (AI Context, Audio/LipSync, QA, MP4 Export)
# ==============================================================================
add_executable(space_engine_cli
    src/cli_main.cpp
)

target_include_directories(space_engine_cli PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/Engine
)

target_link_libraries(space_engine_cli PRIVATE
    space_engine_core
)

if(MSVC)
    target_compile_options(space_engine_cli PRIVATE /W4 /utf-8 /permissive-)
else()
    target_compile_options(space_engine_cli PRIVATE -Wall -Wextra)
endif()

if(SPACE_ENGINE_ENABLE_ASAN)
    if(MSVC)
        target_compile_options(space_engine_core PRIVATE /fsanitize=address /Zi)
        target_compile_options(SpaceEngine PRIVATE /fsanitize=address /Zi)
        target_compile_options(space_engine_cli PRIVATE /fsanitize=address /Zi)
    else()
        target_compile_options(space_engine_core PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(space_engine_core PRIVATE -fsanitize=address,undefined)
        target_compile_options(SpaceEngine PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(SpaceEngine PRIVATE -fsanitize=address,undefined)
        target_compile_options(space_engine_cli PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
        target_link_options(space_engine_cli PRIVATE -fsanitize=address,undefined)
    endif()
endif()

# Copy assets (embedded fonts + shaders + Web Animation Studio SDK/tools + AI Standard) next to executables
add_custom_command(TARGET SpaceEngine POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:SpaceEngine>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/AI_ANIMATION_STANDARD.md"
        "$<TARGET_FILE_DIR:SpaceEngine>/AI_ANIMATION_STANDARD.md"
    COMMENT "Copying Studio assets and AI Animation Standard to output directory"
)

add_custom_command(TARGET space_engine_cli POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:space_engine_cli>/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/AI_ANIMATION_STANDARD.md"
        "$<TARGET_FILE_DIR:space_engine_cli>/AI_ANIMATION_STANDARD.md"
    COMMENT "Copying CLI assets and AI Animation Standard to output directory"
)

# On Windows, deploy Qt runtime DLLs automatically when windeployqt is available
if(WIN32)
    get_target_property(_qmake_exe Qt6::qmake IMPORTED_LOCATION)
    get_filename_component(_qt_bin_dir "${_qmake_exe}" DIRECTORY)
    find_program(WINDEPLOYQT_EXECUTABLE windeployqt HINTS "${_qt_bin_dir}")
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_command(TARGET SpaceEngine POST_BUILD
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                --no-translations
                --no-system-d3d-compiler
                --no-opengl-sw
                "$<TARGET_FILE:SpaceEngine>"
            COMMENT "Deploying Qt 6 runtime libraries"
        )
    endif()
endif()
