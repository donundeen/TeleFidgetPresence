#pragma once

#include <Arduino.h>

#include "FlashPin.h"
#include "HusarnetUdpOsc.h"
#include "App.h"

// Transport glue:
// - Initializes app + husarnet/udp/osc stack
// - Forwards incoming OSC to app
// - Sends app-generated OSC over Husarnet UDP when due
// - Handles peer-connected transition

namespace transport {

static bool g_peerConnectedLatched = false;

inline void setup() {
  app::setup();

  husosc::onOsc(app::onOscMessage);
  husosc::setup();

  // At this point WiFi + Husarnet are up (husosc::setup is synchronous).
  app::onWifiConnected();
  app::onHusarnetJoined();
}

inline void loop() {
  husosc::loop();

  const bool peerNow = husosc::peerConnected();
  if (peerNow && !g_peerConnectedLatched) {
    g_peerConnectedLatched = true;
    app::onPeerConnected();
  }

  OSCMessage m;
  uint8_t scratch[256];
  size_t len = 0;
  if (peerNow && app::takeSendDue() && app::buildOutgoingOsc(m)) {
    const bool ok = husosc::sendOscToPeer(m, scratch, sizeof(scratch), len);
    app::onSendResult(ok);
  }

  app::loop();
}

} // namespace transport

