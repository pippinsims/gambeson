// A tiny web server for the hotspot. It serves one page, and lets that page
// open a WebSocket at /ws for live screens and key presses.
#pragma once
#include <WiFi.h>
#include "pixel_config.h"

const int MAX_SOCKETS = MAX_CONNECTIONS;

struct WebEvents {
    void (*connected)(int socket);
    void (*disconnected)(int socket);
    void (*message)(int socket, const uint8_t* data, int len);
};

void webBegin(const char* page, WebEvents events);
void webUpdate();                                         // accepts browsers, reads messages, notices disconnects
bool webSend(int socket, const uint8_t* data, int len);   // sends one binary message
void webClose(int socket);
