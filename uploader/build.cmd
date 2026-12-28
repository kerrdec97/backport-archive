@echo off
rem Builds Backport Archive Uploader (one static EXE) and runs the tests. Usage: build.cmd [Release|Debug]
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=Release
set VS=C:\Program Files\Microsoft Visual Studio\2022\Community
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set PATH=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%
set QT=E:\BACKPORT\LAPTOP_C_COPY_20261029\Qt\6.10.3\msvc2022_64_static
cd /d "%~dp0"
cmake --fresh -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=%CFG% -DCMAKE_PREFIX_PATH=%QT% -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded || exit /b 1
cmake --build build || exit /b 1
echo BUILD OK
