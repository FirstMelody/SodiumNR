@echo off
setlocal
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
cd /d "%~dp0"
call "%ProgramFiles(x86)%\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
python standalone.py || exit /b 1
python shaders.py || exit /b 1
set ext=.build\external
if not exist %ext%\Detours\lib.X64\detours.lib (
 pushd %ext%\Detours\src
 nmake /nologo || exit /b 1
 popd
)
if not exist .build\src\addons\dlss5 mkdir .build\src\addons\dlss5
rc /nologo /fo out\standalone.res standalone.rc || exit /b 1
cl /nologo /std:c++latest /utf-8 /bigobj /EHsc /MD /O1 /Gy /DNOMINMAX /DUNICODE /D_UNICODE /DNDEBUG /Iout /I.build\src\addons\dlss5 /I%ext%\reshade /I%ext%\Detours\include /I%ext%\DLSS\include /I%ext%\Streamline\include /I%ext%\gtl\include /Foout\standalone.obj /LD standalone.cpp /link /Brepro /OUT:out\SodiumNR.dll out\standalone.res %ext%\Detours\lib.X64\detours.lib user32.lib advapi32.lib shell32.lib ole32.lib dxguid.lib bcrypt.lib psapi.lib gdi32.lib /IMPLIB:out\standalone.lib
