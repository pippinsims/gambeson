@echo off
rem Play Gambeson on this computer, in your browser, without the hardware.
rem It builds whatever is in pixel_game right now, then opens http://localhost:8080.
rem Open more browser tabs there to add more players. Phones can play too: it asks
rem whether they'll join over your WiFi or a hotspot it makes (see simulator\hotspot.ps1),
rem and prints the address to open on them.
cd /d "%~dp0"

rem Use w64devkit if it was unzipped into this folder, otherwise any g++ already on the PATH
if exist "%~dp0w64devkit\bin\g++.exe" set "PATH=%~dp0w64devkit\bin;%PATH%"
where g++ >nul 2>nul
if errorlevel 1 (
  echo Could not find a C++ compiler.
  echo Download w64devkit from https://github.com/skeeto/w64devkit  ^(see Releases^)
  echo and extract it into this folder, so there is a w64devkit folder next to pixel_game.
  pause
  exit /b 1
)

if not exist simulator\build mkdir simulator\build
echo Building Gambeson...
rem Every .cpp in pixel_game, like Arduino, so a new one is never left out
set "SOURCES="
for %%f in (pixel_game\*.cpp) do call set "SOURCES=%%SOURCES%% %%f"
g++ -std=gnu++17 -O2 -DGAMBESON_SIMULATOR -Isimulator\esp32 -Ipixel_game -o simulator\build\Gambeson.exe simulator\main.cpp simulator\runtime.cpp %SOURCES% -lws2_32
if errorlevel 1 (
  echo.
  echo The build failed. The messages above say why.
  pause
  exit /b 1
)
echo.
echo How will phones (and the ESP32) reach this computer?
echo   W  over the WiFi this computer is on: phones join that WiFi too (the ESP32 can't)
echo   H  over a Gambeson hotspot this computer makes: phones and the ESP32 join it
choice /c WH /t 20 /d W /m "W or H (W in 20 seconds)"
if errorlevel 2 powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0simulator\hotspot.ps1" on
echo.
simulator\build\Gambeson.exe
pause
