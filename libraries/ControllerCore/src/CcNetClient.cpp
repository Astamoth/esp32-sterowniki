#include "CcNetClient.h"
#include <errno.h>
#ifdef CC_HOST_TEST
#include <sys/select.h>
#include <sys/socket.h>
#else
#include <lwip/sockets.h>
#endif
// lwip moze definiowac te nazwy jako makra (tak samo robi NetworkClient.cpp).
#undef connect
#undef write
#undef read

size_t CcNetClient::write(const uint8_t* buf, size_t size) {
  int sock = fd();
  if (sock < 0 || !buf || size == 0) return 0;
  uint32_t start = millis();
  size_t sent = 0;
  const char* why = "timeout";
  while (sent < size) {
    uint32_t elapsed = millis() - start;
    if (elapsed >= _writeTimeoutMs) break;
    uint32_t left = _writeTimeoutMs - elapsed;
    fd_set set;
    FD_ZERO(&set);
    FD_SET(sock, &set);
    struct timeval tv;
    tv.tv_sec = left / 1000;
    tv.tv_usec = (left % 1000) * 1000;
    int ready = select(sock + 1, nullptr, &set, nullptr, &tv);
    if (ready == 0) break;                       // caly pozostaly czas minal bez miejsca w buforze
    if (ready < 0) { why = "select error"; break; }
    int n = (int)send(sock, buf + sent, size - sent, MSG_DONTWAIT);
    if (n > 0) { sent += (size_t)n; continue; }
    if (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK) { why = "send error"; break; }
    delay(5);                                    // gniazdo "gotowe", ale brak pamieci: bez petli na pelnych obrotach
  }
  if (sent < size) {
    // Niepelna wiadomosc psuje strumien MQTT, a zablokowane lacze zatrzymaloby kazda nastepna publikacje.
    CC_LOG("[NET] Write failed (%s, %lu ms, %u/%u B); closing connection.\n", why, (unsigned long)(millis() - start),
           (unsigned)sent, (unsigned)size);
    stop();
  }
  return sent;
}
