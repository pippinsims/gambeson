@echo off
rem Play Gambeson on this computer, in your browser, without the hardware.
rem It builds whatever is in pixel_game right now, then opens http://localhost:8080.
rem Open more browser tabs there to add more players.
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
g++ -std=gnu++17 -O2 -DGAMBESON_SIMULATOR -Isimulator\esp32 -Ipixel_game -o simulator\build\Gambeson.exe simulator\main.cpp simulator\runtime.cpp pixel_game\game.cpp pixel_game\pixel_hardware.cpp pixel_game\hotspot.cpp pixel_game\websocket.cpp -lws2_32
if errorlevel 1 (
  echo.
  echo The build failed. The messages above say why.
  pause
  exit /b 1
)
simulator\build\Gambeson.exe
pause
