#pragma once

// Crickit capacitive touch — reads four pads (based on Adafruit cap touch guide)
// (see https://learn.adafruit.com/adafruit-crickit-creative-robotic-interactive-construction-kit/arduino-capacitive-touch )
// Requires: Adafruit Seesaw library (Library Manager: “seesaw”) — includes Adafruit_Crickit.h
//
// If begin() fails: power Crickit, check stacking. Wrong "Board" in Arduino IDE often maps I2C to GPIOs
// that are not the Feather header pins Crickit uses. On ESP32 we retry common Feather pairs after the
// default Wire init. Override if needed:
//   #define CRICKIT_I2C_SDA 23
//   #define CRICKIT_I2C_SCL 22
// before #include "CrickitCapTouch.h"

#include <Arduino.h>
#include <Wire.h>
#include "Adafruit_Crickit.h"

namespace crickit_touch {

static Adafruit_Crickit g_crickit;
static bool g_ok = false;

static constexpr int kNumTouch = 4;
static constexpr uint32_t kPollIntervalMs = 100;

static uint32_t g_lastPollMs = 0;

static void scanI2c() {
  Serial.println("I2C bus scan (looking for seesaw at 0x49):");
  uint8_t n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.print("  found 0x");
      if (a < 16) Serial.print('0');
      Serial.println(a, HEX);
      n++;
    }
  }
  if (n == 0) {
    Serial.println("  (no devices — check wiring, power, SDA/SCL pins)");
  }
}

static inline void initWireForCrickit() {
#if defined(CRICKIT_I2C_SDA) && defined(CRICKIT_I2C_SCL)
  Wire.begin(CRICKIT_I2C_SDA, CRICKIT_I2C_SCL);
#elif defined(PIN_WIRE_SDA) && defined(PIN_WIRE_SCL)
  Wire.begin(PIN_WIRE_SDA, PIN_WIRE_SCL);
#elif defined(SDA) && defined(SCL)
  Wire.begin(SDA, SCL);
#else
  Wire.begin();
#endif
  Wire.setClock(100000);
}

#if defined(ESP32)
static bool tryCrickitWithI2cPins(int sda, int scl) {
  Wire.begin(sda, scl);
  Wire.setClock(100000);
  delay(50);
  return g_crickit.begin();
}
#endif

inline bool setup() {
  initWireForCrickit();
  delay(50);

  if (g_crickit.begin()) {
    Serial.println("Crickit seesaw started (cap touch)");
    g_ok = true;
    return true;
  }

#if defined(ESP32)
  // Generic "ESP32 Dev Module" uses SDA/SCL like 21/22 — not wired to Crickit on a Feather stack.
  // Crickit FeatherWing expects the board’s Feather I2C pins (often SDA=23, SCL=22 on HUZZAH32).
  static const int16_t kFeatherI2cPairs[][2] = {
      {23, 22}, // Adafruit Feather ESP32 / HUZZAH32 + Crickit
      {3, 4},   // Many ESP32-S2 / ESP32-S3 Feathers
      {21, 22}, // Alternate layouts / manual wiring
  };
  for (size_t i = 0; i < sizeof(kFeatherI2cPairs) / sizeof(kFeatherI2cPairs[0]); i++) {
    const int sda = kFeatherI2cPairs[i][0];
    const int scl = kFeatherI2cPairs[i][1];
    if (tryCrickitWithI2cPins(sda, scl)) {
      Serial.print("Crickit seesaw started (cap touch) — I2C SDA=");
      Serial.print(sda);
      Serial.print(" SCL=");
      Serial.println(scl);
      g_ok = true;
      return true;
    }
  }
#endif

  Serial.println("ERROR: Crickit / seesaw did not start (cap touch disabled)");
  scanI2c();
  Serial.println("Hint: Use Tools->Board = your exact Adafruit Feather, or set CRICKIT_I2C_SDA / CRICKIT_I2C_SCL before include.");
  g_ok = false;
  return false;
}

inline bool ok() { return g_ok; }

// Non-blocking: call every loop(); prints all cap values each scan (space-separated, good for Serial Plotter).
inline void poll() {
  if (!g_ok) return;

  const uint32_t now = millis();
  if ((uint32_t)(now - g_lastPollMs) < kPollIntervalMs) return;
  g_lastPollMs = now;

  Serial.print("CAP");
  for (int i = 0; i < kNumTouch; i++) {
    Serial.print(' ');
    Serial.print(g_crickit.touchRead((uint8_t)i));
  }
  Serial.println();
}

} // namespace crickit_touch
