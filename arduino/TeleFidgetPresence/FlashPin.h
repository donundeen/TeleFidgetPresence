#pragma once

#include <Arduino.h>
#include <Ticker.h>

// Async (non-blocking) LED flasher with a small FIFO queue.
// Safe to call from callbacks; actual toggling is timer-driven.

namespace flashpin {

struct FlashRequest {
  uint8_t pin;
  uint16_t flashes;
  uint16_t onMs;
  uint16_t offMs;
};

inline Ticker g_flashTicker;
inline portMUX_TYPE g_flashMux = portMUX_INITIALIZER_UNLOCKED;

static constexpr uint8_t FLASH_Q_SIZE = 8;
inline FlashRequest g_flashQ[FLASH_Q_SIZE];
inline volatile uint8_t g_flashQHead = 0;
inline volatile uint8_t g_flashQTail = 0;

inline volatile bool g_flashActive = false;
inline FlashRequest g_activeReq{};
inline volatile bool g_ledOn = false;
inline volatile uint16_t g_flashesLeft = 0;

inline bool flashQPop(FlashRequest &out) {
  if (g_flashQHead == g_flashQTail) return false;
  out = g_flashQ[g_flashQHead];
  g_flashQHead = (uint8_t)((g_flashQHead + 1) % FLASH_Q_SIZE);
  return true;
}

inline void flashTick();

inline void flashStartNextLocked() {
  FlashRequest req;
  if (!flashQPop(req)) {
    g_flashActive = false;
    g_flashTicker.detach();
    return;
  }

  g_activeReq = req;
  g_flashesLeft = req.flashes;
  g_flashActive = true;
  g_ledOn = false;

  pinMode(req.pin, OUTPUT);
  digitalWrite(req.pin, LOW);

  // Start immediately with ON state.
  digitalWrite(req.pin, HIGH);
  g_ledOn = true;
  g_flashTicker.detach();
  g_flashTicker.attach_ms(req.onMs, flashTick);
}

inline void flashTick() {
  portENTER_CRITICAL(&g_flashMux);
  if (!g_flashActive) {
    portEXIT_CRITICAL(&g_flashMux);
    return;
  }

  const uint8_t pin = g_activeReq.pin;
  if (g_ledOn) {
    digitalWrite(pin, LOW);
    g_ledOn = false;
    if (g_flashesLeft > 0) g_flashesLeft--;
    if (g_flashesLeft == 0) {
      flashStartNextLocked();
      portEXIT_CRITICAL(&g_flashMux);
      return;
    }
    g_flashTicker.detach();
    g_flashTicker.attach_ms(g_activeReq.offMs, flashTick);
  } else {
    digitalWrite(pin, HIGH);
    g_ledOn = true;
    g_flashTicker.detach();
    g_flashTicker.attach_ms(g_activeReq.onMs, flashTick);
  }
  portEXIT_CRITICAL(&g_flashMux);
}

inline void flashPin(uint8_t pinNum, uint16_t numFlashes, uint16_t onMS, uint16_t offMS) {
  if (numFlashes == 0) return;
  if (onMS == 0) onMS = 1;
  if (offMS == 0) offMS = 1;
  if (numFlashes > 1000) numFlashes = 1000;

  const FlashRequest req{pinNum, numFlashes, onMS, offMS};

  portENTER_CRITICAL(&g_flashMux);
  const uint8_t nextTail = (uint8_t)((g_flashQTail + 1) % FLASH_Q_SIZE);
  if (nextTail == g_flashQHead) {
    // Queue full; drop newest request.
    portEXIT_CRITICAL(&g_flashMux);
    return;
  }
  g_flashQ[g_flashQTail] = req;
  g_flashQTail = nextTail;

  if (!g_flashActive) {
    flashStartNextLocked();
  }
  portEXIT_CRITICAL(&g_flashMux);
}

} // namespace flashpin

