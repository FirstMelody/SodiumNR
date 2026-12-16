@echo off
setlocal
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
cd /d "%~dp0"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
cl /nologo /EHsc /std:c++20 /I.build\external\DLSS\include tests\standalone.cpp /Foout\smoke.obj /Feout\smoke.exe d3d11.lib || exit /b 1
dumpbin /imports out\SodiumNR.dll > out\imports.txt
findstr /i reshade out\imports.txt && exit /b 1
out\smoke.exe %*
