@echo off
setlocal enabledelayedexpansion
title LiveWall Build

echo.
echo  ========================================
echo   LiveWall  -  CMake Build
echo  ========================================
echo.

set "SRC=%~dp0"
if "%SRC:~-1%"=="\" set "SRC=%SRC:~0,-1%"
set "BUILD_DIR=%SRC%\build"
set "BIN_DIR=%SRC%\bin"

:: ── Check CMake ───────────────────────────────────────────────────────────────
where cmake >nul 2>&1
if errorlevel 1 (
    echo  [ERROR] cmake not found in PATH.
    echo  Download from https://cmake.org/download/ and add to PATH.
    pause & exit /b 1
)
for /f "tokens=3" %%v in ('cmake --version 2^>nul ^| findstr /i "cmake version"') do set "CMAKE_VER=%%v"
echo  [INFO] CMake %CMAKE_VER%

:: ── Check Ninja ───────────────────────────────────────────────────────────────
where ninja >nul 2>&1
if errorlevel 1 (
    echo  [ERROR] Ninja not found. Ninja is required to avoid Visual Studio
    echo          and IncrediBuild prompts.
    echo.
    echo  Install via any of:
    echo    winget install Ninja-build.Ninja
    echo    scoop  install ninja
    echo    https://github.com/ninja-build/ninja/releases
    echo.
    pause & exit /b 1
)
for /f "tokens=2" %%v in ('ninja --version 2^>nul') do set "NINJA_VER=%%v"
echo  [INFO] Ninja  %NINJA_VER%

:: ── Detect compiler ───────────────────────────────────────────────────────────
set "CMAKE_EXTRA="
set "TOOLCHAIN_NAME="

where clang-cl >nul 2>&1 && (
    set "TOOLCHAIN_NAME=clang-cl"
    set "CMAKE_EXTRA=-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl"
    goto :check_sdk
)
where cl >nul 2>&1 && (
    set "TOOLCHAIN_NAME=MSVC cl"
    set "CMAKE_EXTRA=-DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl"
    goto :check_sdk
)
where g++ >nul 2>&1 && (
    set "TOOLCHAIN_NAME=MinGW g++"
    set "CMAKE_EXTRA=-DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++"
    goto :sdk_done
)

echo  [ERROR] No compiler found. Need clang-cl, cl, or g++.
pause & exit /b 1

:: ── Init Windows SDK (needed for clang-cl and MSVC) ──────────────────────────
:check_sdk
if defined VCINSTALLDIR goto :sdk_done

set "VCVARS="
for %%v in (2022 2019 2017) do (
    for %%e in (Enterprise Professional Community BuildTools) do (
        set "TRY=C:\Program Files\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvarsall.bat"
        if exist "!TRY!" ( set "VCVARS=!TRY!" & goto :init_sdk )
        set "TRY=C:\Program Files (x86)\Microsoft Visual Studio\%%v\%%e\VC\Auxiliary\Build\vcvarsall.bat"
        if exist "!TRY!" ( set "VCVARS=!TRY!" & goto :init_sdk )
    )
)
echo  [WARN] vcvarsall.bat not found. Compiler may fail to find Windows SDK headers.
goto :sdk_done

:init_sdk
echo  [INFO] Initializing Windows SDK via vcvarsall...
call "!VCVARS!" x64 >nul
if errorlevel 1 ( echo  [FAIL] vcvarsall failed & pause & exit /b 1 )
echo  [OK]   Windows SDK ready.

:sdk_done
echo  [INFO] Toolchain : %TOOLCHAIN_NAME%
echo  [INFO] Generator : Ninja
echo  [INFO] Build dir : %BUILD_DIR%
echo  [INFO] Bin dir   : %BIN_DIR%
echo.

:: ── Configure ─────────────────────────────────────────────────────────────────
echo  [1/3] Configuring...
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
if not exist "%BIN_DIR%"   mkdir "%BIN_DIR%"

cmake -S "%SRC%" -B "%BUILD_DIR%" ^
    -G Ninja ^
    %CMAKE_EXTRA% ^
    -DCMAKE_BUILD_TYPE=Release ^
    -DCMAKE_RUNTIME_OUTPUT_DIRECTORY="%BIN_DIR%" ^
    -DCMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE="%BIN_DIR%"

if errorlevel 1 (
    echo.
    echo  [FAIL] Configure failed.
    pause & exit /b 1
)
echo  [OK] Configure done.
echo.

:: ── Build ─────────────────────────────────────────────────────────────────────
echo  [2/3] Building...
cmake --build "%BUILD_DIR%" --config Release --parallel

if errorlevel 1 (
    echo.
    echo  [FAIL] Build failed.
    pause & exit /b 1
)
echo  [OK] Build done.
echo.

:: ── Verify ────────────────────────────────────────────────────────────────────
echo  [3/3] Verifying...
set "MISSING="
if not exist "%BIN_DIR%\livewall_daemon.exe" set "MISSING=1"
if not exist "%BIN_DIR%\livewall.exe"        set "MISSING=1"

if defined MISSING (
    echo  [INFO] Searching build tree for executables...
    for /r "%BUILD_DIR%" %%f in (livewall*.exe) do (
        echo         Found: %%f
        copy /y "%%f" "%BIN_DIR%\" >nul
        echo         Copied to bin\
    )
)

if exist "%BIN_DIR%\livewall_daemon.exe" if exist "%BIN_DIR%\livewall.exe" (
    echo  [OK] livewall_daemon.exe
    echo  [OK] livewall.exe
) else (
    echo  [FAIL] Could not locate built executables.
    pause & exit /b 1
)

echo.
echo  ========================================
echo   Build complete!
echo  ========================================
echo.
echo   Binaries : %BIN_DIR%
echo   Run      : bin\livewall.exe mode particles
echo.
pause