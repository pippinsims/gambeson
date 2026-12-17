// Simulator stand-in for the ESP32 WiFi library. The "hotspot" is this computer:
// browsers connect to http://localhost:8080, or from other devices, to this
// computer's address on port 8080. (Joining a network as a guest only happens
// when the GAMBESON_JOIN test setting says so: see runtime.cpp.)
#pragma once
#include "Arduino.h"

class IPAddress {
public:
    uint8_t bytes[4] = {0, 0, 0, 0};
    IPAddress() {}
    IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : bytes{a, b, c, d} {}
    String toString() const;
};

typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 } wifi_mode_t;
typedef enum { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_SCAN_COMPLETED = 2, WL_CONNECTED = 3,
               WL_CONNECT_FAILED = 4, WL_CONNECTION_LOST = 5, WL_DISCONNECTED = 6 } wl_status_t;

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
    int connect(IPAddress ip, uint16_t port);   // 1 if it connected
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
    bool softAPConfig(IPAddress local_ip, IPAddress gateway, IPAddress subnet);
    bool mode(wifi_mode_t m);
    wl_status_t begin(const char* ssid, const char* passphrase = NULL);
    wl_status_t status();
    IPAddress gatewayIP();
    bool disconnect(bool wifioff = false, bool eraseap = false);
};
extern WiFiClass WiFi;
