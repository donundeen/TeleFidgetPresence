#include <Arduino.h>
#include <AsyncTimer.h>

#include "FlashPin.h"
#include "CrickitCapTouch.h"
#include "HusarnetUdpOsc.h"
#include "HusarnetConfig.h"
#include <OSCMessage.h>

static volatile bool g_sendDue = false;
static bool g_peerLatched = false;
static int32_t g_counter = 1;

static void sendTick() { g_sendDue = true; }

static AsyncTimer g_timer;
static unsigned short g_sendIntervalId = 0;

static void processGreeting(const String &greeting) {
  Serial.print("Greeting: ");
  Serial.println(greeting);
}

static void onRawPacket(const uint8_t *data, size_t len) {
  Serial.print("UDP rx bytes=");
  Serial.println((int)len);
}

static void onOscReceived(OSCMessage &msg) {
  // Add new OSC messages here.
  if (msg.fullMatch("/count")) {
    if (msg.size() >= 1 && msg.isInt(0)) {
      const int32_t v = msg.getInt(0);
      if (v > 0) {
        Serial.print("OSC recv /count ");
        Serial.println(v);
        flashpin::flashPin(LED_BUILTIN, (uint16_t)v, (uint16_t)APP_BLINK_ON_MS, (uint16_t)APP_BLINK_OFF_MS);
        return;
      }
    }
    Serial.println("Invalid /count (expected int32 arg0 > 0)");
    return;
  }

  if (msg.fullMatch("/greeting")) {
    if (msg.size() >= 1 && msg.isString(0)) {
      char buf[128];
      const int n = msg.getString(0, buf, (int)sizeof(buf));
      if (n > 0) {
        Serial.print("OSC recv /greeting ");
        Serial.println(buf);
        processGreeting(String(buf));
        return;
      }
    }
    Serial.println("Invalid /greeting (expected string arg0)");
    return;
  }

  Serial.print("Unhandled OSC address: ");
  Serial.println(msg.getAddress());
}

void setup() {
  Serial.begin(115200);

  pinMode(LED_BUILTIN, OUTPUT);
  digitalWrite(LED_BUILTIN, LOW);
  flashpin::flashPin(LED_BUILTIN, 2, 50, 50);

  crickit_touch::setup();

  husosc::onRaw(onRawPacket);
  husosc::onOsc(onOscReceived);
  husosc::setup();


}

void loop() {
  husosc::loop();

  crickit_touch::poll();

  // Start periodic sending only once peer is connected.
  if (!g_peerLatched && husosc::peerConnected()) {
    g_peerLatched = true;
    flashpin::flashPin(LED_BUILTIN, 6, 50, 50);

    // One-time greeting when peer connection is made.
    {
      uint8_t scratch[128];
      size_t n = 0;
      OSCMessage m("/greeting");
      m.add("hi friends!");
      const bool ok = husosc::sendOscToPeer(m, scratch, sizeof(scratch), n);
      Serial.print("OSC tx bytes=");
      Serial.println((int)n);
      Serial.println(ok ? "OSC sent /greeting \"hi friends!\"" : "OSC send failed (/greeting)");
      m.empty();
    }

    if (g_sendIntervalId != 0) g_timer.cancel(g_sendIntervalId);
    g_sendIntervalId = g_timer.setInterval(sendTick, HUSARNET_SEND_PERIOD_MS);
  }

  g_timer.handle();

  if (g_sendDue && g_peerLatched) {
    g_sendDue = false;

    uint8_t scratch[128];
    size_t n = 0;
    OSCMessage m("/count");
    m.add((int32_t)g_counter);
    const bool ok = husosc::sendOscToPeer(m, scratch, sizeof(scratch), n);
    Serial.print("OSC tx bytes=");
    Serial.println((int)n);
    if (ok) {
      Serial.print("OSC sent /count ");
      Serial.println(g_counter);
    } else {
      Serial.println("OSC send failed");
    }
    m.empty();

    g_counter++;
    if (g_counter > 5) g_counter = 1;
  }

  delay(1);
}



