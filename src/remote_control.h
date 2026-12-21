// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <Arduino.h>

struct RemoteCommand {
  char expression[24];
  int32_t seq;
  bool vibrate;
  uint8_t vibrateLevel;  // 0 none, 1 strong double pulse, 2 extra triple pulse
};

class RemoteControl {
 public:
  void begin();
  void triggerPortal();
  bool isPortalActive() const;
  bool isWifiConnected() const;
  bool takePendingCommand(RemoteCommand& out);

 private:
  static void taskEntry(void* param);
  void taskLoop();
  void startPortal();
  void stopPortal();
  void startStaConnect(const String& ssid, const String& pass);
  void pollBemfa();
  void performWifiScan();
  String buildPortalHtml() const;
  static String htmlEscape(const String& input);
  static bool extractMsg(const String& json, String& msg);
  static bool parseBemfaMsg(const String& raw, char* exprOut, size_t exprSize,
                            int32_t& seqOut, bool& hasSeqOut,
                            uint8_t& vibrateOut);
  void queueCommand(const char* expr, int32_t seq, uint8_t vibrateLevel);

  mutable portMUX_TYPE lock_ = portMUX_INITIALIZER_UNLOCKED;
  volatile bool portalActive_ = false;
  volatile bool portalRequested_ = false;
  volatile bool wifiConnected_ = false;
  volatile bool credsSaved_ = false;
  bool hasPending_ = false;
  RemoteCommand pending_{};

  bool hasInitialSeq_ = false;
  int32_t lastSeq_ = 0;
  bool hasLastSeq_ = false;
  String lastMsg_;
  String cachedScanHtml_;
};
