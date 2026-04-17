#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <husarnet.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <fcntl.h>
#include <errno.h>
#include <AsyncTimer.h>

#include "WifiSecrets.h"
#include "HusarnetConfig.h"
#include <OSCMessage.h>

namespace husosc {

using OscHandler = void (*)(OSCMessage &msg);
using RawHandler = void (*)(const uint8_t *data, size_t len);

static HusarnetClient g_husarnet;
static AsyncTimer g_peerTimer;
static unsigned short g_peerIntervalId = 0;

static int g_udpRxFd = -1;
static int g_udpTxFd = -1;

static bool g_peerConnected = false;

static sockaddr_in6 g_peerAddr{};
static bool g_hasPeerAddr = false;
static String g_selfHostname;
static String g_peerHostname;
static String g_peerIp;

static OscHandler g_oscHandler = nullptr;
static RawHandler g_rawHandler = nullptr;

static inline bool setNonBlocking(int fd) {
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) return false;
  return fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static inline String macAddress() {
  const uint64_t efuseMac = ESP.getEfuseMac();
  uint8_t mac[6];
  mac[0] = (efuseMac >> 40) & 0xFF;
  mac[1] = (efuseMac >> 32) & 0xFF;
  mac[2] = (efuseMac >> 24) & 0xFF;
  mac[3] = (efuseMac >> 16) & 0xFF;
  mac[4] = (efuseMac >> 8) & 0xFF;
  mac[5] = (efuseMac >> 0) & 0xFF;

  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
}

static inline String hostnameFromMac(const String &mac) {
  String suffix = mac;
  suffix.replace(":", "");
  suffix.toLowerCase();
  return String(HUSARNET_HOSTNAME_PREFIX) + suffix;
}

static inline void peerPollTick() {
  // Intentionally empty; we poll via AsyncTimer callback.
}

inline void onOsc(OscHandler cb) { g_oscHandler = cb; }
inline void onRaw(RawHandler cb) { g_rawHandler = cb; }

inline HusarnetClient &client() { return g_husarnet; }

inline bool peerConnected() { return g_peerConnected; }
inline const char *peerHostname() { return g_peerHostname.c_str(); }
inline const char *peerIp() { return g_peerIp.c_str(); }

inline bool sendRawToPeer(const uint8_t *data, size_t len) {
  if (!g_hasPeerAddr || g_udpTxFd < 0) return false;
  const int sent = sendto(g_udpTxFd, data, len, 0, reinterpret_cast<sockaddr *>(&g_peerAddr), sizeof(g_peerAddr));
  return sent > 0;
}

struct BufferPrint : public Print {
  uint8_t *buf = nullptr;
  size_t cap = 0;
  size_t len = 0;
  BufferPrint(uint8_t *b, size_t c) : buf(b), cap(c), len(0) {}
  size_t write(uint8_t c) override {
    if (len >= cap) return 0;
    buf[len++] = c;
    return 1;
  }
  size_t write(const uint8_t *p, size_t n) override {
    if (!p || n == 0) return 0;
    const size_t room = (len < cap) ? (cap - len) : 0;
    if (room == 0) return 0;
    if (n > room) n = room;
    memcpy(buf + len, p, n);
    len += n;
    return n;
  }
};

inline bool sendOscToPeer(OSCMessage &msg, uint8_t *scratch, size_t scratchCap, size_t &outLen) {
  outLen = 0;
  if (!scratch || scratchCap == 0) return false;
  if (!g_hasPeerAddr || g_udpTxFd < 0) return false;

  BufferPrint bp(scratch, scratchCap);
  msg.send(bp);
  outLen = bp.len;
  return (outLen > 0) ? sendRawToPeer(scratch, outLen) : false;
}

inline void setupWifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  Serial.println("Connecting to WiFi");
  if (WiFi.waitForConnectResult() != WL_CONNECTED) {
    Serial.printf("WiFi connection failure (err: %d)\n", WiFi.status());
    delay(5000);
    ESP.restart();
  }
  Serial.print("Local IP: ");
  Serial.println(WiFi.localIP());
}

inline void setupHusarnet(String &outHostname) {
  const String mac = macAddress();
  outHostname = hostnameFromMac(mac);
  g_selfHostname = outHostname;
  Serial.print("MAC: ");
  Serial.println(mac);
  Serial.print("Derived hostname: ");
  Serial.println(outHostname);

  g_husarnet.join(outHostname.c_str(), HUSARNET_JOIN_CODE);
  while (!g_husarnet.isJoined()) {
    Serial.println("Waiting for Husarnet network...");
    delay(1000);
  }
  Serial.println("Husarnet network joined");
  Serial.print("Husarnet IP: ");
  Serial.println(g_husarnet.getIpAddress().c_str());

  flashpin::flashPin(LED_BUILTIN, 5, 50, 50);  // Husarnet joined
}

inline void setupUdpSockets() {
  g_udpRxFd = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
  if (g_udpRxFd < 0) {
    Serial.println("UDP RX socket create failed");
    return;
  }
  const int one = 1;
  setsockopt(g_udpRxFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

  sockaddr_in6 rxAddr{};
  rxAddr.sin6_family = AF_INET6;
  rxAddr.sin6_port = htons(HUSARNET_OSC_UDP_PORT);
  rxAddr.sin6_addr = in6addr_any;
  if (bind(g_udpRxFd, reinterpret_cast<sockaddr *>(&rxAddr), sizeof(rxAddr)) != 0) {
    Serial.println("UDP RX bind failed");
    close(g_udpRxFd);
    g_udpRxFd = -1;
    return;
  }
  setNonBlocking(g_udpRxFd);
  Serial.print("IPv6 UDP listening on port ");
  Serial.println(HUSARNET_OSC_UDP_PORT);

  g_udpTxFd = socket(AF_INET6, SOCK_DGRAM, IPPROTO_UDP);
  if (g_udpTxFd < 0) {
    Serial.println("UDP TX socket create failed");
    return;
  }
  Serial.println("IPv6 UDP TX socket ready");
}

inline void setPeerByIPv6String(const char *ipv6) {
  memset(&g_peerAddr, 0, sizeof(g_peerAddr));
  g_peerAddr.sin6_family = AF_INET6;
  g_peerAddr.sin6_port = htons(HUSARNET_OSC_UDP_PORT);
  if (inet_pton(AF_INET6, ipv6, &g_peerAddr.sin6_addr) == 1) {
    g_hasPeerAddr = true;
  } else {
    g_hasPeerAddr = false;
  }
}

// Forward declaration (used by AsyncTimer callback).
inline void pollPeersAndUpdateState();

inline void startPeerPolling() {
  g_peerConnected = false;
  g_hasPeerAddr = false;
  g_peerHostname = "";
  g_peerIp = "";
  if (g_peerIntervalId != 0) {
    g_peerTimer.cancel(g_peerIntervalId);
    g_peerIntervalId = 0;
  }
  g_peerIntervalId = g_peerTimer.setInterval([]() { pollPeersAndUpdateState(); }, HUSARNET_PEER_POLL_MS);
}

inline bool pollPeersAndMaybeConnect() {
  const auto peers = g_husarnet.listPeers();
  Serial.print("Peer poll (connected peers=");
  Serial.print((int)peers.size());
  Serial.println("):");
  for (const auto &p : peers) {
    Serial.print(" - ");
    Serial.print(p.first.c_str());
    Serial.print(" ");
    Serial.println(p.second.c_str());
  }

  // Auto-select peer so the same firmware can run on both devices:
  // pick the first connected peer that isn't us and isn't "husarnet-local".
  for (const auto &p : peers) {
    if (p.first == "husarnet-local") continue;
    if (g_selfHostname.length() > 0 && p.first == g_selfHostname.c_str()) continue;

    setPeerByIPv6String(p.second.c_str());
    if (g_hasPeerAddr) {
      g_peerConnected = true;
      g_peerHostname = p.first.c_str();
      g_peerIp = p.second.c_str();
      Serial.print("Peer connected: ");
      Serial.print(p.first.c_str());
      Serial.print(" ");
      Serial.println(p.second.c_str());
      return true;
    }
  }
  return false;
}

inline void pollPeersAndUpdateState() {
  const auto peers = g_husarnet.listPeers();
  Serial.print("Peer poll (connected peers=");
  Serial.print((int)peers.size());
  Serial.println("):");
  for (const auto &p : peers) {
    Serial.print(" - ");
    Serial.print(p.first.c_str());
    Serial.print(" ");
    Serial.println(p.second.c_str());
  }

  bool haveCandidate = false;
  std::string candHost;
  std::string candIp;

  for (const auto &p : peers) {
    if (p.first == "husarnet-local") continue;
    if (g_selfHostname.length() > 0 && p.first == g_selfHostname.c_str()) continue;
    candHost = p.first;
    candIp = p.second;
    haveCandidate = true;
    break;
  }

  if (!haveCandidate) {
    if (g_peerConnected) {
      Serial.println("Peer disconnected");
    }
    g_peerConnected = false;
    g_hasPeerAddr = false;
    g_peerHostname = "";
    g_peerIp = "";
    return;
  }

  // If connected peer changed or we weren't connected, (re)select peer.
  if (!g_peerConnected || g_peerHostname != candHost.c_str() || g_peerIp != candIp.c_str()) {
    setPeerByIPv6String(candIp.c_str());
    if (g_hasPeerAddr) {
      const bool wasConnected = g_peerConnected;
      g_peerConnected = true;
      g_peerHostname = candHost.c_str();
      g_peerIp = candIp.c_str();
      if (!wasConnected) {
        Serial.print("Peer connected: ");
        Serial.print(g_peerHostname);
        Serial.print(" ");
        Serial.println(g_peerIp);
      } else {
        Serial.print("Peer updated: ");
        Serial.print(g_peerHostname);
        Serial.print(" ");
        Serial.println(g_peerIp);
      }
    } else {
      // couldn't parse IP
      g_peerConnected = false;
      g_peerHostname = "";
      g_peerIp = "";
    }
  }
}

inline void setup() {
  setupWifi();
  String hostname;
  setupHusarnet(hostname);
  setupUdpSockets();
  startPeerPolling();
}

inline void loop() {
  g_peerTimer.handle();

  if (g_udpRxFd >= 0) {
    for (;;) {
      uint8_t rxBuf[512];
      sockaddr_in6 srcAddr{};
      socklen_t srcLen = sizeof(srcAddr);
      const int len = recvfrom(
        g_udpRxFd,
        rxBuf,
        sizeof(rxBuf),
        0,
        reinterpret_cast<sockaddr *>(&srcAddr),
        &srcLen
      );
      if (len <= 0) {
        // Only log real errors; ignore EWOULDBLOCK/EAGAIN (no data).
        if (len < 0 && errno != EWOULDBLOCK && errno != EAGAIN) {
          Serial.print("recvfrom errno=");
          Serial.println(errno);
        }
        break;
      }

      if (g_rawHandler) g_rawHandler(rxBuf, (size_t)len);

      if (g_oscHandler) {
        OSCMessage msg;
        msg.fill(rxBuf, len);
        if (!msg.hasError()) {
          g_oscHandler(msg);
        } else {
          Serial.print("OSC parse error code=");
          Serial.println((int)msg.getError());
        }
      }
    }
  }

  delay(1);
}

} // namespace husosc

