@echo off
REM Build reVC with the Visual Studio that is installed on this machine.
REM
REM   build.bat                 Debug, d3d12 + vulkan (the supported pair)
REM   build.bat Release         Release, d3d12 + vulkan
REM   build.bat Release d3d12   one platform
REM   build.bat Debug vulkan
REM   build.bat Debug all       also the deprecated d3d9 and gl3
REM   build.bat Debug both --no-premake    reuse the existing project files
REM
REM Direct3D 12 and Vulkan are the renderers this fork is built for. Direct3D 9
REM and OpenGL are deprecated: they still build, but nothing is tested against
REM them and no release ships them.
REM
REM The project files are generated, not edited: premake rewrites build\reVC.sln
REM from premake5.lua, so a file added under src\ is compiled only after this
REM script has run again. That is the step people forget, and a link error about
REM an undefined symbol is what it looks like.
REM
REM Nothing here names a drive or an install path. MSBuild is found through
REM vswhere, which every Visual Studio install ships, so the same script works on
REM a machine with 2019, 2022 or 2026 and from any checkout.

setlocal enableextensions enabledelayedexpansion
cd /d "%~dp0"

set CONFIG=Debug
set PLATFORM=both
set RUNPREMAKE=1

:parse
set "ARG=%~1"
if "%ARG%"=="" goto parsed
if /i "%ARG%"=="debug"   ( set "CONFIG=Debug"   & shift & goto parse )
if /i "%ARG%"=="release" ( set "CONFIG=Release" & shift & goto parse )
if /i "%ARG%"=="d3d9"    ( set "PLATFORM=d3d9"  & shift & goto parse )
if /i "%ARG%"=="gl3"     ( set "PLATFORM=gl3"   & shift & goto parse )
if /i "%ARG%"=="d3d12"   ( set "PLATFORM=d3d12" & shift & goto parse )
if /i "%ARG%"=="vulkan"  ( set "PLATFORM=vulkan" & shift & goto parse )
if /i "%ARG%"=="all"     ( set "PLATFORM=all"   & shift & goto parse )
if /i "%ARG%"=="both"    ( set "PLATFORM=both"  & shift & goto parse )
if /i "%ARG%"=="--no-premake" ( set "RUNPREMAKE=0" & shift & goto parse )
echo unknown argument: %ARG%
echo usage: build.bat [Debug^|Release] [d3d12^|vulkan^|both^|all^|d3d9^|gl3] [--no-premake]
echo   both (default) is d3d12 + vulkan; d3d9 and gl3 are deprecated
exit /b 2
:parsed

REM MSBuild: vswhere first, PATH second. vswhere lives in a fixed place relative
REM to Program Files, which is not a machine path.
set MSBUILD=
set VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe
if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.Component.MSBuild -find MSBuild\**\Bin\MSBuild.exe`) do set MSBUILD=%%i
)
if not defined MSBUILD (
    for /f "delims=" %%i in ('where msbuild 2^>nul') do if not defined MSBUILD set MSBUILD=%%i
)
if not defined MSBUILD (
    echo No MSBuild found: install the "Desktop development with C++" workload,
    echo or run this from a "Developer Command Prompt".
    exit /b 2
)
echo MSBuild: %MSBUILD%

REM One build at a time. MSBuild writes a single .pdb per project, and two
REM builds started at once fail with C1041 "cannot open program database" -
REM which reads like a code error and is not. Two agents share this checkout, so
REM the lock is not politeness; `mkdir` is atomic on Windows, which is what makes
REM this safe without another process.
set "BUILDLOCK=build\.buildlock"
set /a LOCKTRIES=0
:waitlock
2>nul mkdir "%BUILDLOCK%" && goto havelock
set /a LOCKTRIES+=1
if %LOCKTRIES% gtr 450 (
    REM Fifteen minutes is longer than any build here takes, so the holder is
    REM dead - a build that was killed leaves the directory behind. Break it and
    REM say so, rather than failing a build because of a ghost.
    echo Breaking a stale %BUILDLOCK% after fifteen minutes
    rd "%BUILDLOCK%" 2>nul
    set /a LOCKTRIES=0
    goto waitlock
)
timeout /t 2 /nobreak >nul
goto waitlock
:havelock

REM The build reads src\extras\GitSHA1.cpp, which printHash.bat writes from the
REM current commit. A fresh checkout does not have it, and its absence is a
REM confusing compile error rather than a missing file.
if not exist "src\extras\GitSHA1.cpp" (
    echo Generating src\extras\GitSHA1.cpp
    call printHash.bat "src\extras\GitSHA1.cpp"
)

if "%RUNPREMAKE%"=="1" (
    echo Running premake5 vs2022 --with-librw
    call premake5.exe vs2022 --with-librw || goto unlockfail
) else (
    if not exist "build\reVC.sln" (
        echo build\reVC.sln is missing and --no-premake was given
        goto unlockfail
    )
)

set FAILED=0

if "%PLATFORM%"=="d3d9" goto d3d9
if "%PLATFORM%"=="gl3"  goto gl3
if "%PLATFORM%"=="d3d12" goto d3d12
if "%PLATFORM%"=="vulkan" goto vulkan
if "%PLATFORM%"=="all"  goto all
goto both

:all
REM The deprecated pair first, so a run that fails on them still builds the two
REM that ship.
call :build win-amd64-librw_d3d9-oal || set FAILED=1
call :build win-amd64-librw_gl3_glfw-oal || set FAILED=1
call :build win-amd64-librw_d3d12-oal || set FAILED=1
call :build win-amd64-librw_vulkan-oal || set FAILED=1
goto done

:both
REM The supported pair: Direct3D 12 is the default renderer, Vulkan the other.
call :build win-amd64-librw_d3d12-oal || set FAILED=1
call :build win-amd64-librw_vulkan-oal || set FAILED=1
goto done

:d3d9
echo note: d3d9 is deprecated, use d3d12 (the default) or vulkan
call :build win-amd64-librw_d3d9-oal || set FAILED=1
goto done

:gl3
echo note: gl3 is deprecated, use d3d12 (the default) or vulkan
call :build win-amd64-librw_gl3_glfw-oal || set FAILED=1
goto done

:d3d12
call :build win-amd64-librw_d3d12-oal || set FAILED=1
goto done

:vulkan
call :build win-amd64-librw_vulkan-oal || set FAILED=1
goto done

:done
rd "%BUILDLOCK%" 2>nul
if "%FAILED%"=="1" (
    echo BUILD FAILED
    exit /b 1
)
echo BUILD OK: %CONFIG%
exit /b 0

:unlockfail
rd "%BUILDLOCK%" 2>nul
exit /b 1

REM --- one platform -------------------------------------------------------
:build
set "PLAT=%~1"
echo.
echo === %PLAT% ^| %CONFIG%
"%MSBUILD%" build\reVC.sln /p:Configuration=%CONFIG% /p:Platform=%PLAT% /m /v:m /nologo
if errorlevel 1 (
    echo --- %PLAT% %CONFIG% failed
    exit /b 1
)
if /i "%CONFIG%"=="Debug" echo bin\%PLAT%\Debug\reVC.exe
if /i "%CONFIG%"=="Release" echo bin\%PLAT%\Release\reVC.exe
exit /b 0
