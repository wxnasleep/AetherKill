@echo off
setlocal
pushd "%~dp0"
set "AK_VS="
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" for /f "usebackq delims=" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "AK_VS=%%I"
if not defined AK_VS (
    echo Visual Studio C++ x86 build tools were not found.
    exit /b 1
)
call "%AK_VS%\Common7\Tools\VsDevCmd.bat" -arch=x86 -host_arch=x64 >nul
if errorlevel 1 exit /b 1
set VSLANG=1033
if /I "%~1"=="test" goto checks
if /I "%~1"=="gpu-test" goto gpucheck
set "AK_CONFIG=Release GTA-SA"
if /I "%~1"=="Debug" set "AK_CONFIG=Debug GTA-SA"
MSBuild.exe AetherKillAmazing.vcxproj /m /nologo /v:minimal "/p:Configuration=%AK_CONFIG%" /p:Platform=Win32 %2 %3
exit /b %errorlevel%
:checks
if not exist build\checks mkdir build\checks
cl.exe /nologo /EHsc /std:c++17 /W4 /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I source /I third_party\minhook\src tests\selftest.cpp source\SampDiscovery.cpp source\Config.cpp third_party\minhook\src\hde\hde32.c /Fo"build\checks\\" /Fe"build\checks\selftest.exe" /link /incremental:no
if errorlevel 1 exit /b 1
build\checks\selftest.exe %2
exit /b %errorlevel%
:gpucheck
if not exist build\gpu mkdir build\gpu
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools\compile_shaders.ps1
if errorlevel 1 exit /b 1
if not defined PLUGIN_SDK_DIR (echo Set PLUGIN_SDK_DIR to your Plugin-SDK folder.& exit /b 1)
set "AK_SDK=%PLUGIN_SDK_DIR%"
if defined AK_PLUGIN_SDK_DIR set "AK_SDK=%AK_PLUGIN_SDK_DIR%"
cl.exe /nologo /EHsc /std:c++latest /W3 /utf-8 /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DGTASA /DPLUGIN_SGV_10US /DRW /I source /I "%AK_SDK%\shared" /I "%AK_SDK%\shared\game" /I "%AK_SDK%\plugin_sa" /I "%AK_SDK%\plugin_sa\game_sa" /I "%AK_SDK%\plugin_sa\game_sa\enums" /I "%AK_SDK%\plugin_sa\game_sa\rw" tests\renderer_smoke.cpp source\Renderer.cpp source\Config.cpp /Fo"build\gpu\\" /Fe"build\gpu\renderer_smoke.exe" /link d3d9.lib user32.lib /incremental:no
if errorlevel 1 exit /b 1
build\gpu\renderer_smoke.exe
exit /b %errorlevel%

