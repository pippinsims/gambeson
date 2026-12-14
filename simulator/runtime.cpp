// The simulator's versions of the ESP32 functions the sketch uses, and main().
// Works on Windows (Winsock) and on Linux or macOS (POSIX sockets).

#include "Arduino.h"
#include "WiFi.h"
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
int digitalRead(uint8_t) { return HIGH; }   // no buttons on a computer: they always read "not pressed"
void tone(uint8_t, unsigned int, unsigned long) {}
void noTone(uint8_t) {}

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
IPAddress WiFiClass::softAPIP() { return IPAddress(); }
String IPAddress::toString() const { return String("localhost:8080"); }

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
#ifndef _WIN32
  int on = 1;
  setsockopt(NATIVE(fd), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
#endif
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // this computer only
  if (bind(NATIVE(fd), (sockaddr*)&address, sizeof address) != 0 || listen(NATIVE(fd), 8) != 0) {
    printf("\nCould not use port %d. Is Gambeson already running in another window?\n", port);
    exit(1);
  }
  makeNonBlocking(fd);
  printf("\nGambeson is running at http://localhost:%d\n"
         "Open more tabs there to add players. Close this window to stop.\n\n", port);
  fflush(stdout);
  // Open it in the browser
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
