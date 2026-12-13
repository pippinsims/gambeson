// The WiFi hotspot: each browser that opens the page becomes a player.
#pragma once

void hotspotSetup();
void hotspotUpdate();                     // new browsers, key presses, people leaving
void hotspotSend(bool newFrame);          // each browser's sound, and its screen when there's a new frame
