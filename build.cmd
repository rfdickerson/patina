@echo off
setlocal
pushd "%~dp0" || exit /b 1
rem vcvars64 can replace VCPKG_ROOT with the Visual Studio bundled copy.
set "caller_vcpkg=%VCPKG_ROOT%"
if not defined VSINSTALLDIR call :setup || goto fail
if defined caller_vcpkg set "VCPKG_ROOT=%caller_vcpkg%"
set "PATH=%VSINSTALLDIR%VC\Tools\Llvm\x64\bin;%VSINSTALLDIR%Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "deps="
if defined VCPKG_ROOT set "deps=-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"
if defined PATINA_DEPS set "deps=-DCMAKE_PREFIX_PATH=%PATINA_DEPS%"
if not defined deps (
    echo Set VCPKG_ROOT to a vcpkg checkout or PATINA_DEPS to an installed x64-windows prefix.
    goto fail
)
cmake -S . -B build/patina -G Ninja -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_BUILD_TYPE=Release "%deps%" || goto fail
cmake --build build/patina || goto fail
rem The build machine has Visual Studio, but the target machine may have no VC++ runtime.
dumpbin /nologo /dependents build\patina\patina.exe > build\patina\dependencies.txt || goto fail
type build\patina\dependencies.txt
findstr /i "MSVCP VCRUNTIME" build\patina\dependencies.txt >nul
if not errorlevel 1 (
    echo Unexpected Visual C++ runtime DLL dependency.
    goto fail
)
ctest --test-dir build/patina --output-on-failure -j 3 || goto fail
popd
exit /b 0

:setup
set "vswhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%vswhere%" exit /b 1
for /f "usebackq delims=" %%I in (`"%vswhere%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "vsroot=%%I"
if not defined vsroot exit /b 1
call "%vsroot%\VC\Auxiliary\Build\vcvars64.bat"
exit /b %errorlevel%

:fail
popd
exit /b 1
