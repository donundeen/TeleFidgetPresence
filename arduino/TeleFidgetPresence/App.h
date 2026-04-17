#pragma once

#include <Arduino.h>
#include <Ticker.h>

#include "FlashPin.h"
#include "OscLite.h"
#include "HusarnetConfig.h"

// App-specific behavior only:
// - LED patterns at startup / WiFi / Husarnet / peer connected
// - Periodic OSC message generation (incrementing int)
// - Handle incoming OSC and flash LED

namespace app {

static Ticker g_sendTicker;
static volatile bool g_sendDue = false;
static int32_t g_counter = 1;

static inline void sendTick() { g_sendDue = true; }

inline void setup() {
  Serial.begin(115200);

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  flashpin::flashPin(LED_BUILTIN, 2, 50, 50);
}

inline void onWifiConnected() {
  flashpin::flashPin(LED_BUILTIN, 3, 50, 50);
}

inline void onHusarnetJoined() {
  flashpin::flashPin(LED_BUILTIN, 5, 50, 50);
}

inline void onPeerConnected() {
  flashpin::flashPin(LED_BUILTIN, 6, 50, 50);
  g_sendTicker.attach_ms(HUSARNET_SEND_PERIOD_MS, sendTick);
}

inline void onOscMessage(const osclite::MessageView &msg) {
  Serial.print("OSC recv ");
  Serial.print(msg.address);
  Serial.print(" ");
  Serial.println(msg.typeTags ? msg.typeTags : "");

  // If first arg is int32, flash that many times.
  int32_t v = 0;
  if (osclite::argInt32(msg, 0, v) && v > 0) {
    flashpin::flashPin(LED_BUILTIN, (uint16_t)v, (uint16_t)APP_BLINK_ON_MS, (uint16_t)APP_BLINK_OFF_MS);
  }
}

inline bool takeSendDue() {
  if (!g_sendDue) return false;
  g_sendDue = false;
  return true;
}

inline bool buildOutgoingOsc(uint8_t *out, size_t cap, size_t &outLen) {
  outLen = 0;
  if (!out || cap < 32) return false;

  osclite::Builder b;
  if (!b.begin(out, cap, "/count")) return false;
  if (!b.addInt32(g_counter)) return false;
  outLen = b.end();
  if (outLen == 0) return false;

  g_counter++;
  if (g_counter > 5) g_counter = 1;
  return true;
}

inline void onSendResult(bool ok) {
  if (ok) {
    Serial.println("OSC sent");
  } else {
    Serial.println("OSC send failed");
  }
}

inline void loop() {
  // app main loop (optional)
  delay(1);
}

} // namespace app

