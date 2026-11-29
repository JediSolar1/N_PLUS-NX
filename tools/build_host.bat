@echo off
rem nplus-nx: builds the host SDK's code generator (out\host; tools\cfg_host.bat configures it first).
call "%~dp0pc_env.bat" || exit /b 1
if not exist "%~dp0..\out\host\CMakeCache.txt" call "%~dp0cfg_host.bat" || exit /b 1
cmake --build "%~dp0..\out\host" --target rexglue -j 12 %*
