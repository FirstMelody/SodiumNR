@echo off
setlocal
cd /d "%~dp0"
set HTTPS_PROXY=http://127.0.0.1:10808
set HTTP_PROXY=%HTTPS_PROXY%
set GIT_LFS_SKIP_SMUDGE=1
if not exist .build\.git git clone --no-checkout --depth 1 https://github.com/clshortfuse/renodx.git .build || exit /b 1
set rev=bfdb52d3c75a943690ab8eb9e6716bc2ed509492
git -C .build fetch --depth 1 origin %rev% || exit /b 1
git -C .build checkout --detach %rev% || exit /b 1
git -C .build submodule update --init --depth 1 -j 5 external/reshade external/Detours external/DLSS external/Streamline external/gtl || exit /b 1
git -C .build/external/reshade submodule update --init --depth 1 deps/imgui || exit /b 1
