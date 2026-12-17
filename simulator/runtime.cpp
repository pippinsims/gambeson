// The simulator's versions of the ESP32 functions the sketch uses, and main().
// Works on Windows (Winsock) and on Linux or macOS (POSIX sockets).

#include "Arduino.h"
#include "WiFi.h"
#include "pixel_config.h"                // (the hotspot's name, for the list of addresses)
#include <chrono>
#include <thread>

#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN               // newer compilers may define these already
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <winsock2.h>
    #include <ws2tcpip.h>
    #include <iphlpapi.h>                         // (for the list of addresses: see printAddresses)
    #define NATIVE(s) ((SOCKET)(s))                // sockets are kept as intptr_t; this is Windows' own type
    static bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
    static void closeSocket(intptr_t s) { closesocket((SOCKET)s); }
    static void makeNonBlocking(intptr_t s) { u_long on = 1; ioctlsocket((SOCKET)s, FIONBIO, &on); }
    static const int SEND_FLAGS = 0;
#else
    #include <sys/socket.h>
    #include <netinet/in.h>
    #include <netinet/tcp.h>
    #include <unistd.h>
    #include <fcntl.h>
    #include <errno.h>
    #include <arpa/inet.h>
    #include <ifaddrs.h>
    #define NATIVE(s) ((int)(s))
    static bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK; }
    static void closeSocket(intptr_t s) { close((int)s); }
    static void makeNonBlocking(intptr_t s) { fcntl((int)s, F_SETFL, fcntl((int)s, F_GETFL) | O_NONBLOCK); }
    static const int SEND_FLAGS = MSG_NOSIGNAL;
#endif

static const int WEB_PORT = 8080;          // the sketch asks for port 80; the simulator uses 8080

// ---------- Time, randomness, pins ----------
unsigned long millis() {
    static auto start = std::chrono::steady_clock::now();
    return (unsigned long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
}
void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
long random(long howbig) { return howbig > 0 ? rand() % howbig : 0; }
long random(long howsmall, long howbig) { return howbig > howsmall ? howsmall + rand() % (howbig - howsmall) : howsmall; }
void pinMode(uint8_t, uint8_t) {}
// No buttons on a computer: they always read "not pressed". (For testing, the
// GAMBESON_BUTTON_FILE setting names a file listing the pins being pressed.)
int digitalRead(uint8_t pin) {
    const char* path = getenv("GAMBESON_BUTTON_FILE");
    if (!path) return HIGH;
    static unsigned long readAt = 0;
    static bool pressed[64];
    if (millis() - readAt >= 5) {
        readAt = millis();
        for (bool& p : pressed) p = false;
        FILE* f = fopen(path, "r");
        int n;
        while (f && fscanf(f, "%d", &n) == 1) {
            if (n >= 0 && n < 64) pressed[n] = true;
        }
        if (f) fclose(f);
    }
    return (pin < 64 && pressed[pin]) ? LOW : HIGH;
}

// No buzzer: browsers play the sound. (For testing, GAMBESON_SOUND_FILE names a
// file each tone is written to.)
static void soundLog(const char* what, unsigned freq) {
    const char* path = getenv("GAMBESON_SOUND_FILE");
    FILE* f = path ? fopen(path, "a") : nullptr;
    if (!f) return;
    fprintf(f, "%s %u\n", what, freq);
    fclose(f);
}
void tone(uint8_t, unsigned int frequency, unsigned long) { soundLog("tone", frequency); }
void noTone(uint8_t) { soundLog("off", 0); }

// ---------- Serial: prints to this window ----------
HardwareSerial Serial;
void HardwareSerial::begin(unsigned long) {}
size_t HardwareSerial::write(uint8_t c) { fputc(c, stdout); return 1; }
size_t HardwareSerial::write(const uint8_t* b, size_t n) { fwrite(b, 1, n, stdout); fflush(stdout); return n; }
size_t Print::printf(const char* format, ...) {
    char text[1024];
    va_list args;
    va_start(args, format);
    int n = vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return write((const uint8_t*)text, n < (int)sizeof text ? n : (int)sizeof text - 1);
}

// ---------- WiFi: the "hotspot" is this computer ----------
WiFiClass WiFi;
bool WiFiClass::softAP(const char*, const char*, int, int, int, bool) { return true; }
IPAddress WiFiClass::softAPIP() { return IPAddress(127, 0, 0, 1); }
bool WiFiClass::softAPConfig(IPAddress, IPAddress, IPAddress) { return true; }
String IPAddress::toString() const {
    char text[16];
    snprintf(text, sizeof text, "%u.%u.%u.%u", bytes[0], bytes[1], bytes[2], bytes[3]);
    return String(text);
}

// Joining a network: a computer never finds one to join (it hosts the game). For
// testing a device as a guest, GAMBESON_JOIN is the address of the game to join.
static IPAddress joinedGateway;
static wl_status_t wifiStatus = WL_IDLE_STATUS;
bool WiFiClass::mode(wifi_mode_t) { return true; }
wl_status_t WiFiClass::begin(const char*, const char*) {
    const char* join = getenv("GAMBESON_JOIN");
    unsigned a, b, c, d;
    if (join && sscanf(join, "%u.%u.%u.%u", &a, &b, &c, &d) == 4) {
        joinedGateway = IPAddress(a, b, c, d);
        wifiStatus = WL_CONNECTED;
    } else {
        wifiStatus = WL_NO_SSID_AVAIL;
    }
    return wifiStatus;
}
wl_status_t WiFiClass::status() { return wifiStatus; }
IPAddress WiFiClass::gatewayIP() { return joinedGateway; }
bool WiFiClass::disconnect(bool, bool) { wifiStatus = WL_DISCONNECTED; return true; }

int NetworkClient::connect(IPAddress ip, uint16_t port) {
    stop();
    intptr_t s = (intptr_t)socket(AF_INET, SOCK_STREAM, 0);
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    memcpy(&address.sin_addr, ip.bytes, 4);
    if (::connect(NATIVE(s), (sockaddr*)&address, sizeof address) != 0) {
        closeSocket(s);
        return 0;
    }
    makeNonBlocking(s);
    fd = s;
    return 1;
}

// ---------- The list of addresses phones pick from ----------
// Each of this computer's connections is one of these, which says which network a phone
// has to be on to use its address
enum NetKind {
    NET_HOTSPOT,    // the hotspot this computer makes
    NET_WIFI,       // a WiFi this computer is on
    NET_WIRED,      // a network cable
    NET_OTHER,      // can't tell
    NET_VIRTUAL,    // a network inside this computer (VirtualBox, Hyper-V, WSL, Docker, a VPN,
                    // Bluetooth): no phone can reach it, so it isn't listed
};

// What's been listed so far (see printAddress and endList)
struct Listed { bool any, hotspotUp, hotspotAddress; };

// One line of the list: the address, and which network it's for. Not listed: this computer
// itself, networks inside it, and 169.254.x.x (Windows' "no address": not really on a network).
static void printAddress(Listed& listed, const uint8_t b[4], NetKind kind, const char* name, int port) {
    listed.hotspotUp = listed.hotspotUp || kind == NET_HOTSPOT;
    if (b[0] == 127 || kind == NET_VIRTUAL || (b[0] == 169 && b[1] == 254)) return;
    listed.any = true;
    listed.hotspotAddress = listed.hotspotAddress || kind == NET_HOTSPOT;
    printf("  http://%u.%u.%u.%u:%d   ", b[0], b[1], b[2], b[3], port);
    switch (kind) {
        case NET_HOTSPOT: printf("phones on this computer's hotspot, \"%s\"\n", HOTSPOT_NAME); break;
        case NET_WIFI:    printf("phones on the same WiFi as this computer (its \"%s\" connection)\n", name); break;
        case NET_WIRED:   printf("phones on the network this computer's cable goes to (its \"%s\" connection)\n", name); break;
        default:          printf("phones on the same network as this computer's \"%s\" connection\n", name); break;
    }
}

static void endList(const Listed& listed) {
    if (listed.hotspotUp && !listed.hotspotAddress) {
        printf("  (none for this computer's hotspot: if you turned it on, Windows didn't give it its address,\n"
               "   so phones that join it can't get one either. See simulator\\build\\hotspot_log.txt.)\n");
    } else if (!listed.any) {
        printf("  (none found: is this computer's hotspot or WiFi on?)\n");
    }
}

#ifdef _WIN32
// Windows: every connection that's up, with its name and what kind it is. (Windows'
// list of connections is loaded when it's needed, so nothing extra has to be linked.)
static void printAddresses(int port) {
    using GetAdapters = ULONG (WINAPI*)(ULONG, ULONG, PVOID, PIP_ADAPTER_ADDRESSES, PULONG);
    HMODULE library = LoadLibraryA("iphlpapi.dll");
    GetAdapters getAdapters = library ? (GetAdapters)(void*)GetProcAddress(library, "GetAdaptersAddresses") : nullptr;
    ULONG size = 32 * 1024;
    IP_ADAPTER_ADDRESSES* adapters = (IP_ADAPTER_ADDRESSES*)malloc(size);
    Listed listed = {};
    if (getAdapters && getAdapters(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                                   nullptr, adapters, &size) == NO_ERROR) {
        for (IP_ADAPTER_ADDRESSES* a = adapters; a; a = a->Next) {
            if (a->OperStatus != IfOperStatusUp) continue;
            const wchar_t* about = a->Description ? a->Description : L"";
            NetKind kind = wcsstr(about, L"Wi-Fi Direct")      ? NET_HOTSPOT   // (Windows' hotspot is one of these)
                         : wcsstr(about, L"Virtual") || wcsstr(about, L"Bluetooth") || wcsstr(about, L"VPN")
                           || wcsstr(about, L"TAP-") || a->IfType == IF_TYPE_TUNNEL || a->IfType == IF_TYPE_PPP
                                                               ? NET_VIRTUAL
                                      : a->IfType == IF_TYPE_IEEE80211      ? NET_WIFI
                                      : a->IfType == IF_TYPE_ETHERNET_CSMACD ? NET_WIRED
                                                                            : NET_OTHER;
            char name[128] = "";
            if (a->FriendlyName) WideCharToMultiByte(CP_UTF8, 0, a->FriendlyName, -1, name, sizeof name, nullptr, nullptr);
            for (IP_ADAPTER_UNICAST_ADDRESS* u = a->FirstUnicastAddress; u; u = u->Next) {
                const uint8_t* b = (const uint8_t*)&((sockaddr_in*)u->Address.lpSockaddr)->sin_addr;
                printAddress(listed, b, kind, name, port);
            }
        }
    }
    free(adapters);
    endList(listed);
}
#else
// Linux and macOS: every connection with an address. Linux says which are WiFi (and
// NetworkManager's hotspot gives itself 10.42.0.1); macOS doesn't say, so those are NET_OTHER.
static NetKind kindOf(const char* name, const uint8_t b[4]) {
    if (b[0] == 10 && b[1] == 42 && b[2] == 0) return NET_HOTSPOT;
    for (const char* virt : {"docker", "veth", "virbr", "br-", "vbox", "vmnet", "tun", "tap", "wg", "zt", "utun", "bridge"}) {
        if (strncmp(name, virt, strlen(virt)) == 0) return NET_VIRTUAL;
    }
    char path[128];
    snprintf(path, sizeof path, "/sys/class/net/%s", name);
    if (access(path, F_OK) != 0) return NET_OTHER;           // (no /sys: macOS)
    snprintf(path, sizeof path, "/sys/class/net/%s/wireless", name);
    return access(path, F_OK) == 0 ? NET_WIFI : NET_WIRED;
}

static void printAddresses(int port) {
    Listed listed = {};
    ifaddrs* list = nullptr;
    if (getifaddrs(&list) == 0) {
        for (ifaddrs* a = list; a; a = a->ifa_next) {
            if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET) continue;
            const uint8_t* b = (const uint8_t*)&((sockaddr_in*)a->ifa_addr)->sin_addr;
            printAddress(listed, b, kindOf(a->ifa_name, b), a->ifa_name, port);
        }
        freeifaddrs(list);
    }
    endList(listed);
}
#endif

NetworkClient::operator bool() { return fd >= 0; }

uint8_t NetworkClient::connected() {
    if (fd < 0) return 0;
    char c;
    int got = recv(NATIVE(fd), &c, 1, MSG_PEEK);
    if (got == 0) return 0;                  // the browser closed it
    return got > 0 || wouldBlock();
}

int NetworkClient::available() {
    if (fd < 0) return 0;
    char peek[4096];
    int got = recv(NATIVE(fd), peek, sizeof peek, MSG_PEEK);
    return got > 0 ? got : 0;
}

int NetworkClient::read() {
    unsigned char c;
    return recv(NATIVE(fd), (char*)&c, 1, 0) == 1 ? c : -1;
}

size_t NetworkClient::write(uint8_t c) { return write(&c, 1); }

size_t NetworkClient::write(const uint8_t* data, size_t size) {
    size_t sent = 0;
    while (sent < size) {
        int n = send(NATIVE(fd), (const char*)data + sent, (int)(size - sent), SEND_FLAGS);
        if (n > 0) sent += n;
        else if (n < 0 && wouldBlock()) delay(1);
        else break;
    }
    return sent;
}

void NetworkClient::stop() {
    if (fd >= 0) closeSocket(fd);
    fd = -1;
}

int NetworkClient::setNoDelay(bool) {
    int on = 1;
    return setsockopt(NATIVE(fd), IPPROTO_TCP, TCP_NODELAY, (const char*)&on, sizeof on);
}

NetworkServer::NetworkServer(uint16_t) : port(WEB_PORT) {}

void NetworkServer::begin(uint16_t) {
    fd = socket(AF_INET, SOCK_STREAM, 0);
    int on = 1;
#ifdef _WIN32
    // Windows lets a second program use a port that's taken unless it's asked for
    // exclusively: without this, a second Gambeson would quietly start on the same port
    setsockopt(NATIVE(fd), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&on, sizeof on);
#else
    setsockopt(NATIVE(fd), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
    sockaddr_in address = {};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    // This computer, and anything on its networks (phones). Tests set GAMBESON_LOCAL_ONLY: this
    // computer only, so Windows doesn't ask about its firewall for every test game
    address.sin_addr.s_addr = htonl(getenv("GAMBESON_LOCAL_ONLY") ? INADDR_LOOPBACK : INADDR_ANY);
    if (bind(NATIVE(fd), (sockaddr*)&address, sizeof address) != 0 || listen(NATIVE(fd), 8) != 0) {
        printf("\nCould not use port %d. Is Gambeson already running in another window?\n", port);
        exit(1);
    }
    makeNonBlocking(fd);
    printf("\nGambeson is running. On this computer: http://localhost:%d\n"
           "On a phone, open the address for the network the phone is on (each only works on its own):\n", port);
    printAddresses(port);
    printf("Open more tabs to add players. Close this window to stop.\n\n");
    fflush(stdout);
    // Open it in the browser (not while testing: tests/run_all.py sets GAMBESON_NO_BROWSER,
    // since every tab that opens joins the game as a player)
    if (getenv("GAMBESON_NO_BROWSER")) return;
#if defined(_WIN32)
    system("start \"\" http://localhost:8080");
#elif defined(__APPLE__)
    system("open http://localhost:8080 >/dev/null 2>&1 &");
#else
    if (system("xdg-open http://localhost:8080 >/dev/null 2>&1 &") != 0) printf("Open http://localhost:8080 in your browser.\n");
#endif
}

NetworkClient NetworkServer::accept() {
    NetworkClient client;
    intptr_t s = (intptr_t)::accept(NATIVE(fd), nullptr, nullptr);
    if (s >= 0) {
        makeNonBlocking(s);
        client.fd = s;
    }
    return client;
}

// ---------- Run the sketch ----------
void setup();
void loop();

int main() {
#ifdef _WIN32
    WSADATA wsa;
    WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
    setup();
    for (;;) {
        loop();
        std::this_thread::sleep_for(std::chrono::microseconds(200));   // don't spin a CPU core at 100%
    }
}
