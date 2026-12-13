#!/usr/bin/env bash
# Play Gambeson on this computer (Linux or macOS), in your browser, without the hardware.
# It builds whatever is in pixel_game right now, then opens http://localhost:8080.
# Open more browser tabs there to add more players.
# Needs g++ once:  Ubuntu/Debian: sudo apt install g++    Fedora: sudo dnf install gcc-c++
cd "$(dirname "$0")" || exit 1

if ! command -v g++ >/dev/null 2>&1; then
  echo "Could not find a C++ compiler (g++)."
  echo "Install it, for example on Ubuntu or Debian:  sudo apt install g++"
  exit 1
fi

mkdir -p simulator/build
echo "Building Gambeson..."
g++ -std=gnu++17 -O2 -DGAMBESON_SIMULATOR -Isimulator/esp32 -Ipixel_game -o simulator/build/Gambeson \
    simulator/main.cpp simulator/runtime.cpp pixel_game/game.cpp pixel_game/pixel_hardware.cpp \
    pixel_game/hotspot.cpp pixel_game/websocket.cpp || { echo; echo "The build failed. The messages above say why."; exit 1; }
exec simulator/build/Gambeson
