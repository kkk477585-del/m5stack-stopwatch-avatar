// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

// Copy this file to src/remote_secrets.h and fill in your own values.
// src/remote_secrets.h is gitignored and must never be committed.
//
// Leave any unused macro as an empty string "". The firmware still builds
// and runs without src/remote_secrets.h; remote Bemfa polling and the
// default hotspot connection stay disabled until real values are provided.
//
//   cp src/remote_secrets.example.h src/remote_secrets.h

// Bemfa Cloud (巴法云) private key / UID used by HTTP getmsg polling.
#define REMOTE_BEMFA_UID ""

// Bemfa Cloud topic that carries "<expression>|<seq>|<vibrate>" messages.
#define REMOTE_BEMFA_TOPIC ""

// Optional default 2.4 GHz hotspot tried when no Wi-Fi is saved in NVS.
// Leave SSID_1 empty to skip the default hotspot and open the
// StopWatch-WiFi captive portal instead.
#define REMOTE_DEFAULT_WIFI_SSID_1 ""

// Optional alternate default SSID. Useful when a phone hotspot publishes
// two slightly different names (for example iOS CJK/Latin spacing).
#define REMOTE_DEFAULT_WIFI_SSID_2 ""

// Password shared by the optional default hotspot SSIDs above.
#define REMOTE_DEFAULT_WIFI_PASS ""
