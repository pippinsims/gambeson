#!/usr/bin/env bash
# Play Gambeson on this computer (Linux or macOS), in your browser, without the hardware.
# It builds whatever is in pixel_game right now, then opens http://localhost:8080.
# Open more browser tabs there to add more players. Phones can play too: it asks
# whether they'll join over your WiFi or a hotspot it makes (with NetworkManager's
# nmcli), and prints the address to open on them.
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
    pixel_game/hotspot.cpp pixel_game/websocket.cpp pixel_game/guest.cpp || { echo; echo "The build failed. The messages above say why."; exit 1; }
echo
echo "How will phones (and the ESP32) reach this computer?"
echo "  W  over the WiFi this computer is on: phones join that WiFi too (the ESP32 can't)"
echo "  H  over a Gambeson hotspot this computer makes: phones and the ESP32 join it"
read -r -t 20 -p "W or H (W in 20 seconds): " way || echo
if [[ "$way" == [Hh]* ]]; then
  name=$(sed -n 's/^#define HOTSPOT_NAME *"\([^"]*\)".*/\1/p' pixel_game/pixel_config.h)
  password=$(sed -n 's/^#define HOTSPOT_PASSWORD *"\([^"]*\)".*/\1/p' pixel_game/pixel_config.h)
  # NetworkManager makes the hotspot (2.4 GHz: "bg"). It's taken down again when the game stops.
  if command -v nmcli >/dev/null 2>&1 &&
     nmcli device wifi hotspot con-name Gambeson ssid "$name" band bg password "$password"; then
    trap 'nmcli connection down Gambeson >/dev/null 2>&1 && echo "The hotspot is off."' EXIT
    echo "The hotspot is on: \"$name\", password $password."
    echo "(Many WiFi cards can't be on a WiFi and make one at once, so your WiFi may have dropped.)"
  else
    echo "Couldn't make the hotspot. It needs NetworkManager (nmcli) and a WiFi card that can be one."
    echo "The game runs anyway, for phones on this computer's WiFi."
  fi
fi
echo
simulator/build/Gambeson
