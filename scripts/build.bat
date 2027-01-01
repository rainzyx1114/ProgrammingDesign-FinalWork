@echo off
rem Build ds_viz, the CLIs and the tests with the Qt MinGW toolchain.
rem Override QT_ROOT / QT_TOOLS / MSYS2_ROOT if your installs live elsewhere.
setlocal
if "%QT_ROOT%"=="" set QT_ROOT=C:\Qt\6.10.1\mingw_64
if "%QT_TOOLS%"=="" set QT_TOOLS=C:\Qt\Tools
if "%MSYS2_ROOT%"=="" set MSYS2_ROOT=C:\msys64\ucrt64

rem Qt's MinGW must front PATH: its g++/gdb match the Qt libraries' ABI.
set PATH=%QT_ROOT%\bin;%QT_TOOLS%\mingw1310_64\bin;%QT_TOOLS%\CMake_64\bin;%QT_TOOLS%\Ninja;%MSYS2_ROOT%\bin;%PATH%

set REPO=%~dp0..
cmake -G Ninja -DCMAKE_PREFIX_PATH="%QT_ROOT%" -S "%REPO%" -B "%REPO%\build\gui" || exit /b 1
cmake --build "%REPO%\build\gui" || exit /b 1

echo.
echo Build OK.
echo   GUI:   build\gui\ds_viz.exe
echo   Tests: ctest --test-dir build\gui --output-on-failure
endlocal