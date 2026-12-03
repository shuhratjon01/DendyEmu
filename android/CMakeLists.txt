cmake_minimum_required(VERSION 3.16)
project(DendyEmu LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# Зависимости: SDL2 2.30.x и Dear ImGui скачиваются zip-архивами (git НЕ нужен)
# ---------------------------------------------------------------------------
include(FetchContent)

if(ANDROID)
    # Debug-сборка Gradle иначе компилируется без оптимизации (-O0), и ядро эмулятора работает
    # в разы медленнее реального времени. Оптимизируем всегда (отладочные символы остаются).
    set(CMAKE_C_FLAGS_DEBUG   "-O2 -g")
    set(CMAKE_CXX_FLAGS_DEBUG "-O2 -g")
endif()

set(CMAKE_POLICY_VERSION_MINIMUM 3.5 CACHE STRING "" FORCE) # для CMake 4.x и старого CMakeLists SDL2

set(SDL_SHARED ON  CACHE BOOL "" FORCE)
set(SDL_STATIC OFF CACHE BOOL "" FORCE)
set(SDL_TEST   OFF CACHE BOOL "" FORCE)
set(SDL_TESTS  OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)

# DOWNLOAD_EXTRACT_TIMESTAMP есть только в CMake 3.24+ (в CMake 3.22 из Android Studio он ломает URL)
set(DENDY_FC_EXTRA "")
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.24)
    set(DENDY_FC_EXTRA DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
endif()

FetchContent_Declare(
    SDL2
    URL https://github.com/libsdl-org/SDL/archive/refs/tags/release-2.30.9.zip
    ${DENDY_FC_EXTRA}
)
FetchContent_Declare(
    imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.zip
    ${DENDY_FC_EXTRA}
)
FetchContent_MakeAvailable(SDL2 imgui)

if(TARGET SDL2::SDL2)
    set(DENDY_SDL2_TARGET SDL2::SDL2)
else()
    set(DENDY_SDL2_TARGET SDL2)
endif()

# Dear ImGui (ядро + бэкенды SDL2 и SDL_Renderer2)
add_library(imgui_lib STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer2.cpp
)
target_include_directories(imgui_lib PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
if(NOT ANDROID)
    # На Android SDL_MAIN_HANDLED нельзя: main должен превращаться в SDL_main (SDL_main.h)
    target_compile_definitions(imgui_lib PUBLIC SDL_MAIN_HANDLED)
endif()
target_link_libraries(imgui_lib PUBLIC ${DENDY_SDL2_TARGET})

# ---------------------------------------------------------------------------
# Эмулятор
# ---------------------------------------------------------------------------
set(DENDY_SOURCES
    src/main.cpp
    src/Cartridge.cpp
    src/Bus.cpp
    src/CPU6502.cpp
    src/PPU2C02.cpp
    src/APU2A03.cpp
    src/Controller.cpp
    src/GameSession.cpp
    src/Library.cpp
    src/LibraryUI.cpp
    src/Platform.cpp
    src/TouchControls.cpp
)

if(ANDROID)
    # Android: SDLActivity загружает libmain.so и вызывает SDL_main
    add_library(DendyEmu SHARED ${DENDY_SOURCES})
    set_target_properties(DendyEmu PROPERTIES OUTPUT_NAME "main")
else()
    add_executable(DendyEmu WIN32 ${DENDY_SOURCES})
endif()

# third_party: nlohmann/json.hpp и stb/stb_image.h лежат прямо в проекте
target_include_directories(DendyEmu PRIVATE src third_party)

if(ANDROID)
    target_link_libraries(DendyEmu PRIVATE imgui_lib ${DENDY_SDL2_TARGET} log android)
else()
    # Собственная точка входа (SDL_SetMainReady), SDL2main не нужен
    target_compile_definitions(DendyEmu PRIVATE SDL_MAIN_HANDLED)
    target_link_libraries(DendyEmu PRIVATE imgui_lib ${DENDY_SDL2_TARGET})
endif()

if(MSVC)
    target_compile_options(DendyEmu PRIVATE /W3 /utf-8 /bigobj)
    target_compile_options(imgui_lib PRIVATE /utf-8)
    target_compile_definitions(DendyEmu PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
else()
    target_compile_options(DendyEmu PRIVATE -Wall -Wextra)
endif()

if(WIN32)
    enable_language(RC)
    target_sources(DendyEmu PRIVATE app.rc)

    # Диалоги выбора файла (comdlg32) и разбор командной строки (shell32)
    target_link_libraries(DendyEmu PRIVATE comdlg32 shell32)

    # Точка входа main вместо WinMain для оконного приложения без консоли
    target_link_options(DendyEmu PRIVATE "/ENTRY:mainCRTStartup")

    # Автоматически копируем SDL2.dll рядом с exe (для запуска из Visual Studio)
    add_custom_command(TARGET DendyEmu POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:SDL2> $<TARGET_FILE_DIR:DendyEmu>
        COMMENT "Copying SDL2.dll next to DendyEmu.exe"
        VERBATIM
    )
    # Рабочая папка при отладке из VS = папка с exe (там же library.json)
    set_target_properties(DendyEmu PROPERTIES
        VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:DendyEmu>")
    set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT DendyEmu)
endif()