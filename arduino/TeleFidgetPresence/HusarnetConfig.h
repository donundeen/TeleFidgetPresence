#pragma once

// Husarnet connection settings (safe to commit if you want).
// If you consider JOIN_CODE sensitive, keep this file out of git too.

// Join code for the Husarnet network/group both devices share.
#define HUSARNET_JOIN_CODE "dundeen@lcc.ca/mPyq6SqHZXwVfwcU4kf9jH"

// Hostname prefix used to derive per-device hostname from MAC.
#define HUSARNET_HOSTNAME_PREFIX "esp32-"

// UDP port used for OSC traffic over Husarnet.
#define HUSARNET_OSC_UDP_PORT 4242

// How often to poll Husarnet connected peers.
#define HUSARNET_PEER_POLL_MS 10000

// How often to send the app's periodic message.
#define HUSARNET_SEND_PERIOD_MS 5000

// Default LED blink timing (ms) for app feedback.
#define APP_BLINK_ON_MS 120
#define APP_BLINK_OFF_MS 120

