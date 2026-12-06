@echo off
setlocal EnableExtensions EnableDelayedExpansion
rem ProgramFiles(x86) contains parentheses, which break batch IF-blocks;
rem capture it once via delayed expansion into a paren-free variable.
set "ProgramFilesX86=%ProgramFiles(x86)%"
title F2S Fire Protection Platform - Launcher
color 0B

rem ============================================================================
rem  F2S Fire Protection Design and Simulation Platform - One-Click Launcher
rem  1. Detects / installs prerequisites (CMake, MSVC C++, .NET 8, Node.js).
rem  2. Builds the C++20 core and runs its unit tests.
rem  3. Builds the .NET 8 backend and stages the native core library.
rem  4. Installs web (React + Vite) dependencies.
rem  5. Launches the backend API and the web dev server.
rem  Idempotent - already-installed tools are skipped.
rem ============================================================================

set "ROOT=%~dp0"
pushd "%ROOT%"

set "CORE_DIR=%ROOT%core"
set "BUILD_DIR=%CORE_DIR%\build"
set "BACKEND_DIR=%ROOT%backend"
set "WEB_DIR=%ROOT%web"
set "API_DIR=%ROOT%backend\src\Api"
set "TESTS_BIN=%ROOT%backend\tests\BackendTests\bin\Debug\net8.0"
set "CORE_DLL=fire_protection_core.dll"
set "CORE_LIB="

echo.
echo ============================================================================
echo   F2S Fire Protection Platform - Setup and Launch
echo   Repo: %ROOT%
echo ============================================================================
echo.
set "PKG=none"
where winget >nul 2>&1 && set "PKG=winget"
if "%PKG%"=="none" ( where choco >nul 2>&1 && set "PKG=choco" )
if "%PKG%"=="none" ( where scoop >nul 2>&1 && set "PKG=scoop" )
echo  Package manager: %PKG%
if "%PKG%"=="none" (
    echo   WARNING: No winget / choco / scoop found. Auto-install disabled.
    echo   If a required tool is missing you must install it manually.
)

goto :after_install_helper

:install_tool
    if "%PKG%"=="winget" (
        echo   Installing "%~4" via winget ...
        winget install --id %~1 -e --accept-source-agreements --accept-package-agreements
        goto :eof
    )
    if "%PKG%"=="choco" (
        echo   Installing "%~4" via choco ...
        choco install %~2 -y --no-progress
        goto :eof
    )
    if "%PKG%"=="scoop" (
        echo   Installing %~4 via scoop ...
        scoop install %~3
        goto :eof
    )
    goto :eof

:after_install_helper

echo  [1/4] Verifying build tools
echo.
rem Locate CMake: PATH first, then the Visual Studio build-tools copy,
rem then the layout used by a per-user winget install. winget returns
rem success even when the installer only adds CMake to HKCU PATH, which this
rem process cannot see - so probing the usual install dirs is what makes
rem 'installed by winget' actually usable in the same run.
set "CMAKE_BIN="
where cmake >nul 2>&1 && set "CMAKE_BIN=cmake"
if not defined CMAKE_BIN ( for /d %%d in ("%ProgramFiles%\CMake\bin" "%ProgramFilesX86%\CMake\bin" "%LOCALAPPDATA%\Programs\CMake\bin") do if exist "%%~fd\cmake.exe" set "CMAKE_BIN=%%~fd\cmake.exe" )
if not defined CMAKE_BIN ( set "VS_CMAKE=!ProgramFilesX86!\Microsoft Visual Studio\18\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin" & if exist "!VS_CMAKE!\cmake.exe" set "CMAKE_BIN=!VS_CMAKE!\cmake.exe" & if not defined CMAKE_BIN set "VS_CMAKE=!ProgramFilesX86!\Microsoft Visual Studio\17\2022\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin" & if exist "!VS_CMAKE!\cmake.exe" set "CMAKE_BIN=!VS_CMAKE!\cmake.exe" )
if defined CMAKE_BIN (
    if /i not "%CMAKE_BIN%"=="cmake" set "PATH=%CMAKE_BIN%;!PATH!"
    echo   [OK] CMake available ^(%CMAKE_BIN%^).
    goto :cmake_ready
)
echo   [MISSING] CMake.
if "%PKG%"=="none" ( echo   ERROR: Install CMake 3.20+ from https://cmake.org/download/ & goto :fail )
call :install_tool Kitware.CMake cmake cmake "CMake"
echo   Re-probing for a per-user winget install ...
if not defined CMAKE_BIN ( for /d %%d in ("%LOCALAPPDATA%\Programs\CMake\bin") do if exist "%%~fd\cmake.exe" set "CMAKE_BIN=%%~fd\cmake.exe" )
where cmake >nul 2>&1 && set "CMAKE_BIN=cmake"
if defined CMAKE_BIN (
    if /i not "%CMAKE_BIN%"=="cmake" set "PATH=%CMAKE_BIN%;!PATH!"
    echo   [OK] CMake available ^(%CMAKE_BIN%^).
    goto :cmake_ready
)
echo   ERROR: CMake installed but not runnable in this session.
echo   Open a NEW terminal, or add to PATH:
echo     set PATH=C:\Program Files\CMake\bin;%PATH%
goto :fail

:cmake_ready

rem Locate dotnet if winget installed it but it is not yet on this session's PATH.
set "DOTNET_EXE="
where dotnet >nul 2>&1 && set "DOTNET_EXE=dotnet"
if not defined DOTNET_EXE (
    for /d %%d in ("%ProgramFiles%\dotnet" "%LOCALAPPDATA%\Programs\dotnet") do if exist "%%~fd\dotnet.exe" set "DOTNET_EXE=%%~fd\dotnet.exe" & set "PATH=%%~d;!PATH!"
)

rem Detect ANY installed .NET SDK whose major version is 8 or greater.
rem (SDK 8, 9, 10, ... all build this solution; see backend/global.json.)
rem NOTE: no GOTO labels may appear inside a parenthesized IF block; cmd rejects it.
set "DOTNET_SDK_VER="
for /f "tokens=1" %%v in ('dotnet --list-sdks 2^>nul') do (
    echo %%v | findstr /r /c:"^8\." /c:"^9\." /c:"^1[0-9]\." >nul && set "DOTNET_SDK_VER=%%v"
)
if defined DOTNET_SDK_VER (
    echo   [OK] .NET SDK %DOTNET_SDK_VER% is installed ^(8 or newer^).
) else (
    echo   [MISSING] .NET SDK ^(version 8 or newer^).
    if "%PKG%"=="none" ( echo   ERROR: Install any .NET SDK 8 or newer from https://dotnet.microsoft.com/download & goto :fail )
    call :install_tool Microsoft.DotNet.SDK.8 dotnet-sdk-8.0 -- ".NET SDK 8+"
    set "DOTNET_SDK_VER="
    for /f "tokens=1" %%v in ('dotnet --list-sdks 2^>nul') do (
        echo %%v | findstr /r /c:"^8\." /c:"^9\." /c:"^1[0-9]\." >nul && set "DOTNET_SDK_VER=%%v"
    )
    if not defined DOTNET_SDK_VER (
        echo   ERROR: No .NET SDK 8+ detected. Open a NEW terminal after installing, then re-run.
        goto :fail
    )
)
where node >nul 2>&1
if %errorlevel%==0 (
    echo   [OK] Node.js installed.
) else (
    echo   [MISSING] Node.js 20 LTS.
    if "%PKG%"=="none" ( echo   ERROR: Install Node.js 20 LTS from https://nodejs.org/ & goto :fail )
    call :install_tool OpenJS.NodeJS.LTS nodejs-lts nodejs "Node.js LTS"
    where node >nul 2>&1 || ( echo   ERROR: Node.js still not detected. Open a NEW terminal. & goto :fail )
)
echo.

set "VSWHERE=%ProgramFilesX86%\Microsoft Visual Studio\Installer\vswhere.exe"
set "VSPATH="
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VSPATH=%%i"
)
if defined VSPATH (
    echo   [OK] MSVC C++ toolchain found.
) else (
    echo   [MISSING] MSVC C++ Build Tools.
    echo   A Visual Studio Build Tools install exists but lacks the C++ workload.
    echo   Open the Visual Studio Installer, modify that install, and add the
    echo   "Desktop development with C++" workload, then re-run this script.
    if "%PKG%"=="none" ( echo   ERROR: Install "Visual Studio Build Tools" with the C++ workload. & goto :fail )
    call :install_tool Microsoft.VisualStudio.2022.BuildTools visualstudio2022buildtools -- "VS 2022 Build Tools C++"
    if exist "%VSWHERE%" (
        for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath 2^>nul`) do set "VSPATH=%%i"
    )
    if not defined VSPATH ( echo   ERROR: MSVC C++ toolchain still not detected. & goto :fail )
)
echo  [2/4] Building the C++20 computational core
echo.
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"
set "GEN="
if defined VSPATH (
    rem Map the installed Visual Studio major version to a CMake generator.
    echo !VSPATH! | findstr /c:"\18\" >nul && set "GEN=Visual Studio 18 2026"
    echo !VSPATH! | findstr /c:"\17\" >nul && set "GEN=Visual Studio 17 2022"
)
if not defined GEN ( where ninja >nul 2>&1 && set "GEN=Ninja" )
if defined GEN (
    echo   Configuring with generator: %GEN%
    cmake -S "%CORE_DIR%" -B "%BUILD_DIR%" -G "%GEN%" -DCMAKE_BUILD_TYPE=Release
) else (
    echo   Configuring with default generator...
    cmake -S "%CORE_DIR%" -B "%BUILD_DIR%" -DCMAKE_BUILD_TYPE=Release
)
if %errorlevel% neq 0 ( echo   ERROR: CMake configure failed. & goto :fail )
echo   Building C++ core (this may take a few minutes)...
cmake --build "%BUILD_DIR%" --config Release
if %errorlevel% neq 0 ( echo   ERROR: C++ build failed. & goto :fail )
echo   Running C++ unit tests...
ctest --test-dir "%BUILD_DIR%" -C Release --output-on-failure
if %errorlevel% neq 0 ( echo   WARNING: One or more C++ tests failed. Review the output above. )
if exist "%BUILD_DIR%\Release\%CORE_DLL%" set "CORE_LIB=%BUILD_DIR%\Release\%CORE_DLL%"
if not defined CORE_LIB if exist "%BUILD_DIR%\%CORE_DLL%" set "CORE_LIB=%BUILD_DIR%\%CORE_DLL%"
if not defined CORE_LIB (
    echo   ERROR: Could not locate the built core library ^(%CORE_DLL%^).
    goto :fail
)
echo   Core library: %CORE_LIB%
if not exist "%API_DIR%" mkdir "%API_DIR%"
copy /Y "%CORE_LIB%" "%API_DIR%\%CORE_DLL%" >nul
echo   Staged native core at %API_DIR%\%CORE_DLL%
if not exist "%TESTS_BIN%" mkdir "%TESTS_BIN%"
copy /Y "%CORE_LIB%" "%TESTS_BIN%\%CORE_DLL%" >nul
echo.

echo  [3/4] Restoring and building the .NET 8 backend
echo.
rem The solution and projects live under backend/src (not backend/).
set "BACKEND_OK=1"
set "SOLUTION=%BACKEND_DIR%\src\FirePlatform.slnx"
set "API_PROJ=%BACKEND_DIR%\src\Api\Api.csproj"
if not exist "%SOLUTION%" ( echo   ERROR: Solution not found: %SOLUTION% & goto :fail )
echo   Restoring NuGet packages...
dotnet restore "%SOLUTION%"
if errorlevel 1 ( echo   WARNING: dotnet restore failed - the API may not start. & set "BACKEND_OK=0" )
echo   Building backend (Debug)...
dotnet build "%SOLUTION%" -c Debug --no-restore
if errorlevel 1 ( echo   WARNING: backend build failed - the API may not start. & set "BACKEND_OK=0" )
echo   Running backend tests...
dotnet test "%BACKEND_DIR%\tests\BackendTests\BackendTests.csproj" -c Debug --no-build
if errorlevel 1 ( echo   WARNING: Backend tests reported failures. Continuing. )
echo.

echo  [4/4] Installing web (React + Vite) dependencies
echo.
cd /d "%WEB_DIR%"
if not exist "node_modules" (
    echo   Installing npm dependencies ^(first run^)...
    call npm install
    if errorlevel 1 ( echo   WARNING: npm install failed - the web UI may not start. )
) else (
    echo   [OK] npm dependencies already installed.
)
echo.

echo ============================================================================
echo   Launching the platform
echo ============================================================================
echo.
echo   Backend API  : http://localhost:5031   (Swagger: /swagger)
echo   Web UI (Vite): http://localhost:5173
echo.
rem Launch each service from its own helper script (avoids nested-quote and
rem path-with-spaces problems in `start`).
start "F2S Backend API" "%ROOT%run_backend.bat"
timeout /t 3 /nobreak >nul
start "F2S Web UI" "%ROOT%run_web.bat"
timeout /t 6 /nobreak >nul
start "" http://localhost:5173
echo.
echo   Platform is starting. You can close THIS window.
echo.
echo   Press any key to close this window ^(the API and UI keep running^)...
pause >nul
popd
exit /b 0

:fail
echo.
echo ============================================================================
echo   SETUP FAILED - see the messages above.
echo ============================================================================
echo   Common fixes:
echo     * Open a NEW terminal so freshly installed tools are on PATH.
echo     * Install the .NET 8 SDK (or newer) from https://dotnet.microsoft.com/download
echo     * Install Visual Studio Build Tools with the "Desktop development with
echo       C++" workload ^(includes the MSVC compiler and Windows SDK^).
echo     * Ensure internet connectivity for package downloads.
echo ============================================================================
popd
echo.
echo   Press any key to close this window...
pause >nul
exit /b 1
