@echo off
setlocal

set BUILD_DIR=build
set CONFIG=Release

echo [1/2] Configuring CMake...
cmake -S . -B %BUILD_DIR%
if errorlevel 1 (
    echo CMake configuration failed.
    exit /b 1
)

echo [2/2] Building %CONFIG%...
cmake --build %BUILD_DIR% --config %CONFIG%
if errorlevel 1 (
    echo Build failed.
    exit /b 1
)

echo.
echo Build succeeded.
echo Output: %BUILD_DIR%\%CONFIG%\AutoShutdown.exe

endlocal
