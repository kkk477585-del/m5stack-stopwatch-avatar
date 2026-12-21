// SPDX-License-Identifier: AGPL-3.0-or-later

#include "remote_control.h"

#if __has_include("remote_secrets.h")
#include "remote_secrets.h"
#else
#define REMOTE_BEMFA_UID ""
#define REMOTE_BEMFA_TOPIC ""
#define REMOTE_DEFAULT_WIFI_SSID_1 ""
#define REMOTE_DEFAULT_WIFI_SSID_2 ""
#define REMOTE_DEFAULT_WIFI_PASS ""
#endif

#include <DNSServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>

namespace {

constexpr const char* kPrefsNamespace = "wifi";
constexpr const char* kApSsid = "StopWatch-WiFi";
constexpr uint16_t kDnsPort = 53;
constexpr uint32_t kStaConnectTimeoutMs = 25000;
constexpr uint32_t kPollIntervalMs = 2500;
constexpr uint32_t kHttpTimeoutMs = 4000;
constexpr uint32_t kTaskStackBytes = 12288;

DNSServer* dnsServer = nullptr;
WebServer* webServer = nullptr;

}  // namespace

void RemoteControl::begin() {
  xTaskCreatePinnedToCore(taskEntry, "remote_ctrl", kTaskStackBytes, this, 1,
                          nullptr, 0);
}

void RemoteControl::triggerPortal() {
  portENTER_CRITICAL(&lock_);
  portalRequested_ = true;
  portEXIT_CRITICAL(&lock_);
}

bool RemoteControl::isPortalActive() const { return portalActive_; }

bool RemoteControl::isWifiConnected() const { return wifiConnected_; }

bool RemoteControl::takePendingCommand(RemoteCommand& out) {
  bool got = false;
  portENTER_CRITICAL(&lock_);
  if (hasPending_) {
    out = pending_;
    hasPending_ = false;
    got = true;
  }
  portEXIT_CRITICAL(&lock_);
  return got;
}

void RemoteControl::taskEntry(void* param) {
  static_cast<RemoteControl*>(param)->taskLoop();
}

String RemoteControl::htmlEscape(const String& input) {
  String out;
  out.reserve(input.length() + 16);
  for (size_t i = 0; i < input.length(); ++i) {
    const char c = input[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else if (c == '\'') out += "&#39;";
    else out += c;
  }
  return out;
}

void RemoteControl::performWifiScan() {
  cachedScanHtml_ = "";
  const int count = WiFi.scanNetworks(false, false, false, 200);
  if (count <= 0) {
    cachedScanHtml_ = "<div class='empty'>未扫描到 2.4GHz Wi-Fi，可手动输入名称</div>";
    WiFi.scanDelete();
    return;
  }

  // Deduplicate SSIDs keeping strongest RSSI (up to 12 networks)
  String seen[12];
  int shown = 0;
  for (int i = 0; i < count && shown < 12; ++i) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    bool dup = false;
    for (int j = 0; j < shown; ++j) {
      if (seen[j] == ssid) {
        dup = true;
        break;
      }
    }
    if (dup) continue;
    seen[shown++] = ssid;

    const int32_t rssi = WiFi.RSSI(i);
    const bool locked = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    const String escaped = htmlEscape(ssid);
    cachedScanHtml_ += "<button type='button' class='net' onclick=\"pick('";
    for (size_t k = 0; k < ssid.length(); ++k) {
      const char c = ssid[k];
      if (c == '\\' || c == '\'') cachedScanHtml_ += '\\';
      cachedScanHtml_ += c;
    }
    cachedScanHtml_ += "')\"><span>" + escaped + "</span><span class='meta'>" +
                       String(locked ? "🔒 " : "") + String(rssi) + " dBm</span></button>";
  }
  WiFi.scanDelete();
}

String RemoteControl::buildPortalHtml() const {
  String html;
  html.reserve(3072);
  html += F("<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
            "<meta name='viewport' content='width=device-width,initial-scale=1'>"
            "<title>StopWatch 配网</title><style>"
            "body{font-family:-apple-system,BlinkMacSystemFont,sans-serif;background:#111;color:#f5f5f5;margin:0;padding:18px;}"
            ".card{max-width:420px;margin:0 auto;background:#1c1c1e;border-radius:16px;padding:20px;box-shadow:0 8px 24px rgba(0,0,0,.4);}"
            "h1{font-size:20px;margin:0 0 6px;}p{color:#aaa;font-size:13px;margin:0 0 14px;line-height:1.5;}"
            "label{display:block;font-size:13px;color:#ccc;margin:12px 0 6px;}"
            "input{width:100%;box-sizing:border-box;padding:12px;border-radius:10px;border:1px solid #333;background:#2c2c2e;color:#fff;font-size:15px;}"
            ".btn{width:100%;margin-top:16px;padding:13px;border:0;border-radius:12px;background:#0a84ff;color:#fff;font-size:16px;font-weight:600;cursor:pointer;}"
            ".list{margin:10px 0 14px;display:flex;flex-direction:column;gap:8px;max-height:220px;overflow-y:auto;}"
            ".net{display:flex;justify-content:space-between;align-items:center;width:100%;padding:10px 12px;border-radius:10px;border:1px solid #333;background:#252528;color:#fff;font-size:14px;text-align:left;cursor:pointer;}"
            ".meta{color:#8e8e93;font-size:12px;}.row{display:flex;justify-content:space-between;align-items:center;}"
            "a{color:#64d2ff;font-size:13px;text-decoration:none;}.empty{color:#888;font-size:13px;padding:8px 0;}"
            "</style></head><body><div class='card'><h1>StopWatch Wi-Fi 配网</h1>"
            "<p>请选择或输入 2.4GHz Wi-Fi（或开启“最大兼容性”的手机热点）。</p>"
            "<div class='row'><label style='margin:0'>附近网络</label><a href='/?rescan=1'>重新扫描</a></div>"
            "<div class='list'>");
  html += cachedScanHtml_;
  html += F("</div><form method='POST' action='/save'>"
            "<label for='ssid'>Wi-Fi 名称 (SSID)</label>"
            "<input id='ssid' name='ssid' required maxlength='64' placeholder='输入或点击上方网络'>"
            "<label for='pass'>Wi-Fi 密码</label>"
            "<input id='pass' name='pass' type='password' maxlength='64' placeholder='无密码可留空'>"
            "<button class='btn' type='submit'>保存并连接</button></form></div>"
            "<script>function pick(s){document.getElementById('ssid').value=s;document.getElementById('pass').focus();}</script>"
            "</body></html>");
  return html;
}

void RemoteControl::startStaConnect(const String& ssid, const String& pass) {
  wifiConnected_ = false;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("[Remote] Connecting to Wi-Fi: %s\n", ssid.c_str());
}

void RemoteControl::startPortal() {
  if (portalActive_) return;
  wifiConnected_ = false;
  WiFi.disconnect(true);
  delay(100);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1),
                    IPAddress(255, 255, 255, 0));
  WiFi.softAP(kApSsid);
  delay(150);

  performWifiScan();

  if (!dnsServer) dnsServer = new DNSServer();
  dnsServer->start(kDnsPort, "*", IPAddress(192, 168, 4, 1));

  if (!webServer) webServer = new WebServer(80);
  webServer->on("/", HTTP_GET, [this]() {
    if (webServer->hasArg("rescan")) {
      performWifiScan();
    }
    webServer->send(200, "text/html; charset=utf-8", buildPortalHtml());
  });
  webServer->on("/save", HTTP_POST, [this]() {
    String ssid = webServer->arg("ssid");
    String pass = webServer->arg("pass");
    ssid.trim();
    if (ssid.length() == 0) {
      webServer->send(400, "text/html; charset=utf-8",
                      "<h3>Wi-Fi 名称不能为空</h3><a href='/'>返回</a>");
      return;
    }
    Preferences prefs;
    if (prefs.begin(kPrefsNamespace, false)) {
      prefs.putString("ssid", ssid);
      prefs.putString("pass", pass);
      prefs.end();
    }
    webServer->send(
        200, "text/html; charset=utf-8",
        "<!DOCTYPE html><html lang='zh-CN'><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<style>body{font-family:sans-serif;background:#111;color:#fff;text-align:center;padding:48px 20px;}</style>"
        "</head><body><h2>已保存，正在连接 Wi-Fi...</h2>"
        "<p style='color:#aaa'>配网热点将自动关闭，可切回原网络。</p></body></html>");
    Serial.printf("[Remote] Saved Wi-Fi credentials for: %s\n", ssid.c_str());
    // Signal taskLoop to exit portal and reconnect after response flushes
    credsSaved_ = true;
  });
  const auto redirectToRoot = []() {
    webServer->sendHeader("Location", "http://192.168.4.1/", true);
    webServer->send(302, "text/plain", "");
  };
  webServer->on("/generate_204", HTTP_GET, redirectToRoot);
  webServer->on("/hotspot-detect.html", HTTP_GET, redirectToRoot);
  webServer->on("/ncsi.txt", HTTP_GET, redirectToRoot);
  webServer->on("/connecttest.txt", HTTP_GET, redirectToRoot);
  webServer->onNotFound(redirectToRoot);
  webServer->begin();

  portalActive_ = true;
  Serial.println("[Remote] Captive portal started: StopWatch-WiFi (192.168.4.1)");
}

void RemoteControl::stopPortal() {
  if (!portalActive_) return;
  if (webServer) {
    webServer->stop();
    delete webServer;
    webServer = nullptr;
  }
  if (dnsServer) {
    dnsServer->stop();
    delete dnsServer;
    dnsServer = nullptr;
  }
  WiFi.softAPdisconnect(true);
  portalActive_ = false;
  Serial.println("[Remote] Captive portal stopped");
}

namespace {

const char* const kValidExpressions[] = {
    "idle",   "listening", "thinking", "happy", "excited", "curious",
    "confused", "angry",   "surprised", "sad",   "sleepy",  "dizzy",
    "wink",     "squint",  "cozy",      "pout",  "sweat",
};

String trimCopy(String value) {
  value.trim();
  return value;
}

bool isValidExpression(const String& name) {
  for (const char* valid : kValidExpressions) {
    if (name == valid) return true;
  }
  return false;
}

}  // namespace

// Extracts the first JSON string value for "msg" (Bemfa getmsg response).
// Returns false if the key is missing. An empty string value returns true
// with msg == "".
bool RemoteControl::extractMsg(const String& json, String& msg) {
  const String pattern = "\"msg\"";
  int idx = json.indexOf(pattern);
  if (idx < 0) return false;
  idx = json.indexOf(':', idx + pattern.length());
  if (idx < 0) return false;
  ++idx;
  while (idx < static_cast<int>(json.length()) &&
         (json[idx] == ' ' || json[idx] == '\t')) {
    ++idx;
  }
  if (idx >= static_cast<int>(json.length()) || json[idx] != '"') return false;
  ++idx;
  msg = "";
  while (idx < static_cast<int>(json.length())) {
    const char c = json[idx];
    if (c == '\\' && idx + 1 < static_cast<int>(json.length())) {
      const char n = json[idx + 1];
      msg += (n == 'n' || n == 'r' || n == 't') ? ' ' : n;
      idx += 2;
      continue;
    }
    if (c == '"') return true;
    msg += c;
    ++idx;
  }
  return false;
}

// Parses "<expression>|<seq>|<vibrate>" (vibrate optional) or a bare
// expression name. vibrate: "1"/"true" -> level 1, "2" or higher -> level 2,
// "0"/"false"/empty -> level 0. Returns false for empty/unparsable messages.
bool RemoteControl::parseBemfaMsg(const String& raw, char* exprOut,
                                  size_t exprSize, int32_t& seqOut,
                                  bool& hasSeqOut, uint8_t& vibrateOut) {
  String msg = trimCopy(raw);
  if (msg.length() == 0) return false;

  String expr = msg;
  hasSeqOut = false;
  seqOut = 0;
  vibrateOut = 0;

  const int p1 = msg.indexOf('|');
  if (p1 >= 0) {
    expr = trimCopy(msg.substring(0, p1));
    const int p2 = msg.indexOf('|', p1 + 1);
    String seqStr = trimCopy(p2 >= 0 ? msg.substring(p1 + 1, p2)
                                     : msg.substring(p1 + 1));
    if (seqStr.length() == 0) return false;
    char* endPtr = nullptr;
    const long parsed = strtol(seqStr.c_str(), &endPtr, 10);
    if (endPtr == seqStr.c_str() || *endPtr != '\0') return false;
    seqOut = static_cast<int32_t>(parsed);
    hasSeqOut = true;
    if (p2 >= 0) {
      const String vibStr = trimCopy(msg.substring(p2 + 1));
      if (vibStr == "1" || vibStr.equalsIgnoreCase("true")) {
        vibrateOut = 1;
      } else {
        char* vibEnd = nullptr;
        const long level = strtol(vibStr.c_str(), &vibEnd, 10);
        if (vibStr.length() > 0 && vibEnd != vibStr.c_str() &&
            *vibEnd == '\0' && level >= 2) {
          vibrateOut = 2;
        }
      }
    }
  }
  expr.toLowerCase();
  if (!isValidExpression(expr) || expr.length() >= exprSize) return false;
  strncpy(exprOut, expr.c_str(), exprSize - 1);
  exprOut[exprSize - 1] = '\0';
  return true;
}

void RemoteControl::queueCommand(const char* expr, int32_t seq, uint8_t vibrateLevel) {
  portENTER_CRITICAL(&lock_);
  strncpy(pending_.expression, expr, sizeof(pending_.expression) - 1);
  pending_.expression[sizeof(pending_.expression) - 1] = '\0';
  pending_.seq = seq;
  pending_.vibrate = vibrateLevel > 0;
  pending_.vibrateLevel = vibrateLevel;
  hasPending_ = true;
  portEXIT_CRITICAL(&lock_);
}

void RemoteControl::pollBemfa() {
  if (REMOTE_BEMFA_UID[0] == '\0' || REMOTE_BEMFA_TOPIC[0] == '\0') {
    return;
  }

  WiFiClient client;
  HTTPClient http;
  String url = "http://apis.bemfa.com/va/getmsg?uid=";
  url += REMOTE_BEMFA_UID;
  url += "&topic=";
  url += REMOTE_BEMFA_TOPIC;
  url += "&type=3";
  if (!http.begin(client, url)) return;
  http.setTimeout(kHttpTimeoutMs);
  http.setConnectTimeout(kHttpTimeoutMs);
  const int code = http.GET();
  if (code == HTTP_CODE_OK) {
    const String body = http.getString();
    String msg;
    const bool haveMsg = extractMsg(body, msg);
    if (haveMsg) msg = trimCopy(msg);

    char expr[24] = {0};
    int32_t seq = 0;
    bool hasSeq = false;
    uint8_t vibrate = 0;
    const bool parsed =
        haveMsg && parseBemfaMsg(msg, expr, sizeof(expr), seq, hasSeq, vibrate);

    if (!hasInitialSeq_) {
      // First successful poll after boot: remember what is already stored
      // on the cloud and never replay it later.
      hasInitialSeq_ = true;
      if (parsed) {
        lastSeq_ = hasSeq ? seq : 0;
        hasLastSeq_ = hasSeq;
        lastMsg_ = msg;
        if (strcmp(expr, "idle") != 0) {
          queueCommand(expr, seq, false);
        }
        Serial.printf("[Remote] Initial Bemfa state synced: %s\n", msg.c_str());
      } else {
        lastMsg_ = "";
        hasLastSeq_ = false;
        Serial.println("[Remote] Initial Bemfa state empty/unparsed");
      }
    } else if (parsed) {
      bool isNew = false;
      if (hasSeq) {
        isNew = !hasLastSeq_ || seq != lastSeq_;
      } else {
        isNew = msg != lastMsg_;
      }
      lastMsg_ = msg;
      if (hasSeq) {
        lastSeq_ = seq;
        hasLastSeq_ = true;
      }
      if (isNew) {
        queueCommand(expr, hasSeq ? seq : 0, vibrate);
        Serial.printf("[Remote] New Bemfa command: %s\n", msg.c_str());
      }
    }
  } else {
    Serial.printf("[Remote] Bemfa poll HTTP %d\n", code);
  }
  http.end();
}

void RemoteControl::taskLoop() {
  // Small delay on boot so Core 1 display/touch init finishes cleanly first
  vTaskDelay(pdMS_TO_TICKS(500));

  String savedSsid;
  String savedPass;
  auto loadCreds = [&]() {
    Preferences prefs;
    if (prefs.begin(kPrefsNamespace, true)) {
      savedSsid = prefs.getString("ssid", "");
      savedPass = prefs.getString("pass", "");
      prefs.end();
    } else {
      savedSsid = "";
      savedPass = "";
    }
  };

  loadCreds();
  uint32_t staStartedAtMs = 0;
  uint32_t lastPollMs = 0;
  bool everConnected = false;
  bool usingDefaultHotspot = false;
  bool triedAltDefaultSsid = false;
  String altDefaultSsid;

  if (savedSsid.length() == 0) {
    if (REMOTE_DEFAULT_WIFI_SSID_1[0] == '\0') {
      // No NVS credentials and no default hotspot: open the captive portal
      // so the user can enter Wi-Fi without failing the remote-control task.
      Serial.println(
          "[Remote] No saved Wi-Fi and no default hotspot; starting portal");
      startPortal();
    } else {
      // No saved NVS Wi-Fi yet: scan briefly to match exact iPhone hotspot SSID
      // (handles iOS CJK/Latin spacing ambiguity between SSID_1 and SSID_2).
      usingDefaultHotspot = true;
      String chosenSsid = REMOTE_DEFAULT_WIFI_SSID_1;
      altDefaultSsid = REMOTE_DEFAULT_WIFI_SSID_2;
      WiFi.mode(WIFI_STA);
      const int n = WiFi.scanNetworks(false, false, false, 180);
      for (int i = 0; i < n; ++i) {
        const String found = WiFi.SSID(i);
        if (found == REMOTE_DEFAULT_WIFI_SSID_1) {
          chosenSsid = REMOTE_DEFAULT_WIFI_SSID_1;
          altDefaultSsid = REMOTE_DEFAULT_WIFI_SSID_2;
          break;
        }
        if (REMOTE_DEFAULT_WIFI_SSID_2[0] != '\0' &&
            found == REMOTE_DEFAULT_WIFI_SSID_2) {
          chosenSsid = REMOTE_DEFAULT_WIFI_SSID_2;
          altDefaultSsid = REMOTE_DEFAULT_WIFI_SSID_1;
          break;
        }
      }
      WiFi.scanDelete();
      savedSsid = chosenSsid;
      savedPass = REMOTE_DEFAULT_WIFI_PASS;
      startStaConnect(savedSsid, savedPass);
      staStartedAtMs = millis();
    }
  } else {
    startStaConnect(savedSsid, savedPass);
    staStartedAtMs = millis();
  }

  for (;;) {
    bool manualPortal = false;
    portENTER_CRITICAL(&lock_);
    if (portalRequested_) {
      manualPortal = true;
      portalRequested_ = false;
    }
    portEXIT_CRITICAL(&lock_);

    if (manualPortal) {
      if (!portalActive_) {
        startPortal();
      }
    }

    if (portalActive_) {
      if (dnsServer) dnsServer->processNextRequest();
      if (webServer) webServer->handleClient();

      if (credsSaved_) {
        credsSaved_ = false;
        loadCreds();
        // Let HTTP response flush to phone before shutting down AP
        for (int i = 0; i < 50; ++i) {
          if (webServer) webServer->handleClient();
          vTaskDelay(pdMS_TO_TICKS(20));
        }
        stopPortal();
        everConnected = false;
        usingDefaultHotspot = false;
        if (savedSsid.length() > 0) {
          startStaConnect(savedSsid, savedPass);
          staStartedAtMs = millis();
        }
      }
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }

    // STA mode
    const bool connected = (WiFi.status() == WL_CONNECTED);
    if (connected && !wifiConnected_) {
      wifiConnected_ = true;
      everConnected = true;
      lastPollMs = 0;
      Serial.printf("[Remote] Wi-Fi connected, IP: %s\n",
                    WiFi.localIP().toString().c_str());
    } else if (!connected && wifiConnected_) {
      wifiConnected_ = false;
      Serial.println("[Remote] Wi-Fi disconnected, auto-reconnecting...");
    }

    if (!connected) {
      if (!everConnected && savedSsid.length() > 0) {
        const uint32_t elapsed = millis() - staStartedAtMs;
        if (usingDefaultHotspot && !triedAltDefaultSsid && elapsed >= 13000) {
          triedAltDefaultSsid = true;
          if (altDefaultSsid.length() > 0) {
            savedSsid = altDefaultSsid;
            Serial.printf("[Remote] Trying alternate default SSID: %s\n",
                          savedSsid.c_str());
            startStaConnect(savedSsid, savedPass);
            staStartedAtMs = millis();
          }
        } else if (elapsed >= (usingDefaultHotspot ? 13000 : kStaConnectTimeoutMs)) {
          Serial.println("[Remote] STA connect timed out -> starting portal");
          usingDefaultHotspot = false;
          startPortal();
        }
      }
      vTaskDelay(pdMS_TO_TICKS(200));
      continue;
    }

    const uint32_t now = millis();
    if (REMOTE_BEMFA_UID[0] != '\0' && REMOTE_BEMFA_TOPIC[0] != '\0' &&
        (lastPollMs == 0 || (now - lastPollMs >= kPollIntervalMs))) {
      lastPollMs = now;
      pollBemfa();
    }

    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
