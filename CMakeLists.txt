cmake_minimum_required(VERSION 3.20)
project(AutoShutdown VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows subsystem (no console window)
if(MSVC)
    add_compile_options(/W4 /utf-8)
    # Unicode support
    add_definitions(-DUNICODE -D_UNICODE)
endif()

add_compile_definitions(
    _WIN32_WINNT=0x0601
    WINVER=0x0601
    NOMINMAX
)

set(SOURCES
    src/main.cpp
    src/ui/MainWindow.cpp
    src/core/ShutdownScheduler.cpp
    src/core/NetworkMonitor.cpp
    src/core/Settings.cpp
    src/resource.rc
)

add_executable(AutoShutdown WIN32 ${SOURCES})

# Static CRT: embed the runtime into the exe so it runs on Win10 machines
# without the Visual C++ Redistributable installed.
if(MSVC)
    set_property(TARGET AutoShutdown PROPERTY
        MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

target_include_directories(AutoShutdown PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/ui
    ${CMAKE_SOURCE_DIR}/src/core
)

# Link required Windows libraries
target_link_libraries(AutoShutdown PRIVATE
    kernel32
    user32
    gdi32
    comctl32
    shell32
    iphlpapi       # IP Helper API for network stats
    advapi32       # For shutdown privileges
    PowrProf       # Sleep/hibernate APIs
    uxtheme
    dwmapi
)

# Embed a custom manifest that declares Win10/11 compatibility so that
# Windows does not apply legacy compatibility shims.
if(MSVC)
    target_link_options(AutoShutdown PRIVATE
        /MANIFEST:EMBED
        "/MANIFESTINPUT:${CMAKE_SOURCE_DIR}/AutoShutdown.manifest")
endif()

set_target_properties(AutoShutdown PROPERTIES
    OUTPUT_NAME "AutoShutdown"
)
