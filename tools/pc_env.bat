@echo off
rem Sets up the Windows host toolchain for building ReXGlue projects:
rem   - MSVC headers/libs + Windows SDK (VS 2022 Build Tools, vcvars64)
rem   - VS-bundled CMake and Ninja (never the MSYS2 cmake: it mangles Windows paths)
rem   - LLVM clang driving the MSVC ABI (-target x86_64-pc-windows-msvc), linked with lld-link
rem Usage: call tools\pc_env.bat, then run cmake with %REX_CMAKE_COMPILERS%.
rem nplus-nx (2026-11-29): this PC's locations (VS 2022 Build Tools, LLVM in Program Files, Python 3.13), after
rem burnout-nx's pc_env.bat; tools\local_env.bat (ignored by git) can override any of them.
if exist "%~dp0local_env.bat" call "%~dp0local_env.bat"
if not defined VSROOT set "VSROOT=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
if not defined LLVM_BIN set "LLVM_BIN=C:/Program Files/LLVM/bin"
if not defined PYTHON_DIR set "PYTHON_DIR=%LOCALAPPDATA%\Programs\Python\Python313"
rem devkitPro's installer sets DEVKITPRO to an MSYS path (/opt/devkitpro) that CMake on Windows cannot use.
if not defined DEVKITPRO set "DEVKITPRO=C:/devkitPro"
if "%DEVKITPRO:~0,1%"=="/" set "DEVKITPRO=C:/devkitPro"
if not defined RENDERDOC_DIR set "RENDERDOC_DIR=G:\Codex\X360-Switch_Porting\RenderDoc_1.46_64"
call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin;%VSROOT%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "PATH=%PYTHON_DIR%;%PATH%"
set "PYTHON_EXE=%PYTHON_DIR%/python.exe"
set "PYTHON_EXE=%PYTHON_EXE:\=/%"
set REX_CMAKE_COMPILERS="-DCMAKE_C_COMPILER=%LLVM_BIN%/clang.exe" "-DCMAKE_CXX_COMPILER=%LLVM_BIN%/clang++.exe" -DCMAKE_C_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_CXX_COMPILER_TARGET=x86_64-pc-windows-msvc -DCMAKE_LINKER_TYPE=LLD "-DCMAKE_RC_COMPILER=%LLVM_BIN%/llvm-rc.exe" "-DCMAKE_AR=%LLVM_BIN%/llvm-ar.exe" "-DCMAKE_C_FLAGS=-march=x86-64-v2" "-DCMAKE_CXX_FLAGS=-march=x86-64-v2" "-DPYTHON_EXECUTABLE=%PYTHON_EXE%" "-DPython3_EXECUTABLE=%PYTHON_EXE%" -DFETCHCONTENT_FULLY_DISCONNECTED=ON
rem The code generator writes the loaded game image here (tools\post_codegen.py: ro_constants.py and the entry modes
rem of flush_mode_flow.py read it). Game data: never committed or distributed.
set "REXGLUE_DUMP_IMAGE=%~dp0..\out\renut_image.bin"
exit /b 0
