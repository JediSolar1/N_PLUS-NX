@echo off
rem Builds the Switch NRO: app\out\switch\renut.nro
rem Usage: tools\build_switch.bat [extra cmake --build args]
rem   BUILD_DIR (env) another build folder; CMAKE_EXTRA (env) more configure options for a new folder
rem   (docs/building.md: -DBANJO_PGO=generate, or -DBANJO_PGO=use -DBANJO_SWITCH_LTO=ON).
rem   GUARD_FORMS (env) ON / OFF: the localized copies' guard forms (SASRT_HOT_GUARD_FORMS; port 78, sasrt-nx's idea 27),
rem   set in the folder's cache when it holds the other value. Unset, a new folder has none (the option's Switch
rem   default): tools\build_switch_guard.bat builds app\out\switch-guard with them, for guard and verify runs.
rem   IN_PLACE (env) ON / OFF: the localized copies in place of their generated functions (SASRT_HOT_IN_PLACE; port
rem   81), set in the folder's cache when it holds the other value.
rem nplus-nx (2026-11-29): this PC's toolchain through tools\pc_env.bat (VS 2022 Build Tools' CMake and Ninja, Python
rem 3.13, DEVKITPRO=C:/devkitPro), and deko3d only: NVK is not linked (REXGLUE_SWITCH_NVK=OFF, PLUME_SWITCH_NVK_LINK=OFF,
rem burnout-nx's working form). Start it from PowerShell or CMD, not Git Bash (it mangles DEVKITPRO).
call "%~dp0pc_env.bat" || exit /b 1
set "ROOT=%~dp0.."
if "%NVK_SDK%"=="" set "NVK_SDK=%DEVKITPRO%/portlibs/switch"
if "%BUILD_DIR%"=="" set "BUILD_DIR=%ROOT%\app\out\switch"
if "%JOBS%"=="" set "JOBS=10"
if not exist "%BUILD_DIR%\CMakeCache.txt" (
  cmake -S "%ROOT%\app" -B "%BUILD_DIR%" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
    "-DCMAKE_TOOLCHAIN_FILE=%ROOT%\tools\switch\cmake\switch-devkitA64.cmake" ^
    "-DREXSDK_DIR=%ROOT%\sdk" "-DREXGLUE_SWITCH_NVK_SDK=%NVK_SDK%" ^
    -DREXGLUE_SWITCH_NVK=OFF -DPLUME_SWITCH_NVK_LINK=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON ^
    "-DBANJO_GLSLANG_VALIDATOR=%RENDERDOC_DIR:\=/%/plugins/spirv/glslangValidator.exe" ^
    "-DRENUT_DXC_SPIRV_DLL=%RENDERDOC_DIR:\=/%/plugins/d3d12/dxcompiler.dll" ^
    "-DPYTHON_EXECUTABLE=%PYTHON_EXE%" "-DPython3_EXECUTABLE=%PYTHON_EXE%" %CMAKE_EXTRA% || exit /b 1
)
set "BANJO_IN_PLACE=%IN_PLACE%"
if "%BANJO_IN_PLACE%"=="" if /i "%GUARD_FORMS%"=="ON" set "BANJO_IN_PLACE=OFF"
set "BANJO_RECONFIGURE="
if not "%BANJO_IN_PLACE%"=="" findstr /x /i /c:"SASRT_HOT_IN_PLACE:BOOL=%BANJO_IN_PLACE%" "%BUILD_DIR%\CMakeCache.txt" >nul || set "BANJO_RECONFIGURE=-DSASRT_HOT_IN_PLACE=%BANJO_IN_PLACE%"
if not "%GUARD_FORMS%"=="" findstr /x /i /c:"SASRT_HOT_GUARD_FORMS:BOOL=%GUARD_FORMS%" "%BUILD_DIR%\CMakeCache.txt" >nul || set "BANJO_RECONFIGURE=%BANJO_RECONFIGURE% -DSASRT_HOT_GUARD_FORMS=%GUARD_FORMS%"
if not "%BANJO_RECONFIGURE%"=="" (
  cmake %BANJO_RECONFIGURE% "%BUILD_DIR%" || exit /b 1
)
cmake --build "%BUILD_DIR%" -j %JOBS% %*
