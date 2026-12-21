@echo off
rem ---------------------------------------------------------------------------
rem  The Small Island - one-click build (Windows, 64-bit).
rem  Uses g++, cmake and ninja from PATH. Whatever is missing is downloaded to
rem  %TEMP%\TheSmallIsland-tools (SHA-256 verified, nothing is installed).
rem  CMake then fetches the SDL3 source (also verified).
rem  Result: build\TheSmallIsland.exe and build\TheSmallIsland.scr
rem  Pass "nopause" to skip the final pause.
rem ---------------------------------------------------------------------------
setlocal
cd /d "%~dp0"
set "TOOLS=%TEMP%\TheSmallIsland-tools"
if not exist "%TOOLS%" mkdir "%TOOLS%"
if exist "%TOOLS%\w64devkit\bin\g++.exe" set "PATH=%TOOLS%\w64devkit\bin;%PATH%"
if exist "%TOOLS%\cmake-4.4.3-windows-x86_64\bin\cmake.exe" set "PATH=%TOOLS%\cmake-4.4.3-windows-x86_64\bin;%PATH%"
if exist "%TOOLS%\ninja.exe" set "PATH=%TOOLS%;%PATH%"

echo [1/3] Looking for the build tools...
where g++ >nul 2>nul && where windres >nul 2>nul && goto have_gcc
echo       Downloading w64devkit 2.12.0 ...
call :fetch "https://github.com/skeeto/w64devkit/releases/download/v2.12.0/w64devkit-x64-2.12.0.7z.exe" w64devkit.7z.exe 1d4842404cc394b15e49978707e8995c8ba29da366bcd2c34561381ddd556d5e || goto fail
"%TOOLS%\w64devkit.7z.exe" -o"%TOOLS%" -y >nul || goto fail
set "PATH=%TOOLS%\w64devkit\bin;%PATH%"
:have_gcc
where cmake >nul 2>nul && goto have_cmake
echo       Downloading CMake 4.4.3 ...
call :fetch "https://github.com/Kitware/CMake/releases/download/v4.4.3/cmake-4.4.3-windows-x86_64.zip" cmake.zip 4d52ebab7193a698651639ed80d8d04fd903358843572cf44c7fd234cb7c26ab || goto fail
call :unzip cmake.zip || goto fail
set "PATH=%TOOLS%\cmake-4.4.3-windows-x86_64\bin;%PATH%"
:have_cmake
where ninja >nul 2>nul && goto have_ninja
echo       Downloading Ninja 1.13.2 ...
call :fetch "https://github.com/ninja-build/ninja/releases/download/v1.13.2/ninja-win.zip" ninja.zip 07fc8261b42b20e71d1720b39068c2e14ffcee6396b76fb7a795fb460b78dc65 || goto fail
call :unzip ninja.zip || goto fail
set "PATH=%TOOLS%;%PATH%"
:have_ninja

echo [2/3] Configuring...
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc -DCMAKE_CXX_COMPILER=g++ || goto fail
echo [3/3] Building (SDL3 takes a couple of minutes the first time)...
cmake --build build || goto fail
echo.
echo  Done: %~dp0build\TheSmallIsland.scr
set "RC=0"
goto end

:fetch
powershell -NoProfile -Command "$ProgressPreference='SilentlyContinue'; [Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12; Invoke-WebRequest -UseBasicParsing -Uri '%~1' -OutFile '%TOOLS%\%~2'; if ((Get-FileHash -Algorithm SHA256 -LiteralPath '%TOOLS%\%~2').Hash -ne '%~3') { Remove-Item -LiteralPath '%TOOLS%\%~2'; Write-Host 'SHA-256 does not match: deleted.'; exit 1 }"
exit /b %errorlevel%

:unzip
powershell -NoProfile -Command "$ProgressPreference='SilentlyContinue'; Expand-Archive -Force -LiteralPath '%TOOLS%\%~1' -DestinationPath '%TOOLS%'"
exit /b %errorlevel%

:fail
echo.
echo  ERROR: the build did not finish, see the messages above.
set "RC=1"

:end
if /i not "%~1"=="nopause" pause
exit /b %RC%
