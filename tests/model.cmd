@echo off
setlocal
cd /d "%~dp0.."
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
cl /nologo /EHsc /std:c++20 /DUNICODE tests\model.cpp /Foout\model.obj /Feout\model.exe || exit /b 1
out\model.exe "%~f1" "%~f2"
