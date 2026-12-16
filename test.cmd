@echo off
setlocal
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
cd /d "%~dp0"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
if not exist out\fixture mkdir out\fixture
cl /nologo /EHsc /std:c++20 tests\control.cpp /Foout\control.obj /Feout\control.exe || exit /b 1
out\control.exe || exit /b 1
cl /nologo /EHsc /std:c++20 /DFIXTURE /LD tests\control.cpp /Foout\fixture.obj /link /OUT:out\fixture\renodx-dlss5.addon64 /IMPLIB:out\fixture.lib || exit /b 1
dumpbin /exports out\renodx-dlss5.addon64 > out\exports.txt || exit /b 1
findstr SodiumNR_GetApi out\exports.txt || exit /b 1
findstr RenoDX_NR_GetControlApi out\exports.txt || exit /b 1
dotnet run --project tests\Test.csproj
