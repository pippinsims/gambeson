// Simulator stand-in for the ESP32 WiFi library. The "hotspot" is this computer:
// browsers connect to http://localhost:8080.
#pragma once
#include "Arduino.h"

class IPAddress {
public:
  String toString() const;
};

class NetworkClient : public Stream {
public:
  intptr_t fd = -1;
  explicit operator bool();
  uint8_t connected();
  int available() override;
  int read() override;
  size_t write(uint8_t c) override;
  size_t write(const uint8_t* buf, size_t size) override;
  void stop();
  int setNoDelay(bool nodelay);
};

class NetworkServer {
public:
  int port;
  intptr_t fd = -1;
  NetworkServer(uint16_t port = 80);
  void begin(uint16_t port = 0);
  NetworkClient accept();
};

typedef NetworkClient WiFiClient;
typedef NetworkServer WiFiServer;

class WiFiClass {
public:
  bool softAP(const char* ssid, const char* passphrase = NULL, int channel = 1, int ssid_hidden = 0,
              int max_connection = 4, bool ftm_responder = false);
  IPAddress softAPIP();
};
extern WiFiClass WiFi;
