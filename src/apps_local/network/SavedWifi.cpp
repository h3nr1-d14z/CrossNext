#include "SavedWifi.h"

#include <Arduino.h>
#include <WiFi.h>

#include "WifiCredentialStore.h"

namespace savedwifi {
Result join(const std::function<bool()>& shouldAbort) {
  if (WiFi.status() == WL_CONNECTED) return Result::Joined;
  WIFI_STORE.loadFromFile();  // not read at boot
  const auto cred = WIFI_STORE.findCredential(WIFI_STORE.getLastConnectedSsid());
  if (!cred) return Result::NoNetwork;
  // As the Wi-Fi screen does it: no stale auto-connect, strongest access point.
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true);
  delay(100);
  WiFi.setScanMethod(WIFI_ALL_CHANNEL_SCAN);
  WiFi.setSortMethod(WIFI_CONNECT_AP_BY_SIGNAL);
  WiFi.begin(cred->ssid.c_str(), cred->password.empty() ? nullptr : cred->password.c_str());
  const unsigned long started = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (shouldAbort && shouldAbort()) return Result::Stopped;
    if (millis() - started >= 20000) return Result::NotJoined;
    delay(50);
  }
  return Result::Joined;
}
}  // namespace savedwifi
