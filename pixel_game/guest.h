// The device as a guest: if another machine is already running the game on
// HOTSPOT_NAME (a computer's hotspot, or another device), this one joins its
// network and is just a screen, buttons, and a buzzer for it, like a browser.
#pragma once

bool guestSetup();     // joins HOTSPOT_NAME if it's there. True if it did (then use guestUpdate, not the game)
void guestUpdate();    // the host's screen and sound in, this device's button presses out
