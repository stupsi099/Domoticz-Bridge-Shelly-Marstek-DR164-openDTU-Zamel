/*
Erdacht von Stupsi99 & erstellt durch Gemini & überprüft durch ChatGPT
Shelly-, Marstek-, OpenDTU-, Zamel-MEW01- & OpenBeken-to-Domoticz Bridge v2.4 (HTTP/MQTT output)
(16 Geräte-Slots + LittleFS Config Speicher + Gen1/Gen2/Pro3/Pro4PM/3EM + Marstek Modbus TCP + Marstek CT-Reset + OpenDTU Summe & Einzel-WR + Zamel MEW-01 MQTT Broker + OpenBeken Plug HTTP + Vorzeichen-Umkehr + Leistungsfarbe Grün/Rot + Config Backup/Restore (.json) + OTA + Reboot)
Tabs im Projektordner:
  1. Shelly_Domoticz_Bridge.ino  (Hauptprogramm, LittleFS-Speicher, PicoMQTT-Broker, Webserver-Handler, Backup/Restore & Loop)
  2. shelly_api.h                (Shelly HTTP/Digest-Auth, OpenBeken HTTP, Marstek Modbus TCP, OpenDTU API, Zamel MQTT, Schaltbefehle & Domoticz API)
  3. webpages.h                  (HTML, CSS & JavaScript für / und /config)
  4. admin / password            (default user & password)
  5. Wifi reconnect
*/

#include <WiFi.h>
#include <esp_system.h>
#include <HTTPClient.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <mbedtls/md.h>
#include <PicoMQTT.h>
#include <PubSubClient.h>

#define MAX_DEVICES 16
#define CONFIG_FILE "/config.json"

WebServer server(80);
PicoMQTT::Server mqttServer(1883);
WiFiClient domoMqttNetwork;
PubSubClient domoMqttClient(domoMqttNetwork);

// Netzwerk & Domoticz Einstellungen
String wifiSsid       = "ssid";
String wifiPass       = "password";
String hostName       = "shelly-bridge";
bool useStaticIp      = false;
String staticIpStr    = "192.168.1.95";
String gatewayStr     = "192.168.1.1";
String subnetStr      = "255.255.255.0";
String dnsStr         = "192.168.1.1";

String domoIp         = "192.168.1.20";
uint16_t domoPort     = 8080;
String domoUser       = "";
String domoPass       = "";
String domoTransport  = "http";
String domoMqttIp     = "";
uint16_t domoMqttPort = 1883;
String domoMqttUser   = "";
String domoMqttPass   = "";
uint32_t nextDomoMqttConnectAttempt = 0;
String adminPass      = "password"; // Nur Passwort, kein Benutzername
String adminSessionToken = "";       // Sitzungstoken, wird nach erfolgreicher Anmeldung erzeugt
const char* authCookieName = "SBSESSION";
uint32_t pollInterval = 5000;  // Abfrageintervall Geräte (ms)
uint32_t domoInterval = 10000; // Sendeintervall Domoticz (ms)

// Geräte-Struktur (Konfiguration + Live-Daten)
struct ShellyDevice {
  // Konfiguration (in LittleFS gespeichert)
  bool active;
  String name;
  String model; // "gen2_1ch", "gen2_2ch", "gen2_3ch", "gen2_4ch", "gen1_1ch", "gen1_2ch", "pro3em", "3em_gen1", "marstek", "opendtu", "opendtu_inv", "zamel_mew01", "openbeken"
  String ip;
  String invSerial; // Seriennummer für OpenDTU Einzel-Wechselrichter
  String mqttTopic; // Optionaler Topic-Prefix / ID für Zamel MEW-01
  String domoTransport;
  String user;
  String pass;
  bool invertSign;
  int colorMode; // 0 = Standard, 1 = + Rot / - Grün, 2 = - Rot / + Grün

  // Domoticz IDX Felder (0 = deaktiviert)
  int idxSw1;
  int idxSw2;
  int idxSw3;
  int idxSw4;
  int idxPwr1;
  int idxCnt1;
  int idxPwr2;
  int idxCnt2;
  int idxPwr3;
  int idxCnt3;
  int idxPwr4;
  int idxCnt4;
  int idxL1;
  int idxL2;
  int idxL3;
  int idxVolt;
  int idxCurr;
  int idxTemp;
  int idxSoc;

  // Live-Messwerte (RAM)
  bool online;
  String statusTxt;
  unsigned long lastMqttMsg;
  bool state1;
  bool state2;
  bool state3;
  bool state4;
  float power1;
  float energy1; // in Wh
  float power2;
  float energy2; // in Wh
  float power3;
  float energy3; // in Wh
  float power4;
  float energy4; // in Wh
  float l1;
  float l2;
  float l3;
  float voltage;
  float current;
  float temp;
  int soc;
};

ShellyDevice devs[MAX_DEVICES];

unsigned long nextPollDue[MAX_DEVICES] = {0};
unsigned long nextDomoDue[MAX_DEVICES] = {0};
int currentPollIdx = 0;
int currentDomoIdx = 0;
bool apModeActive          = false;
bool mdnsStarted           = false;
bool wifiWasConnected      = false;
uint32_t wifiOutageStart   = 0;
uint32_t lastWifiRetry     = 0;
uint32_t apStartTime       = 0;
const uint32_t WIFI_RETRY_INTERVAL = 30000UL;   // WLAN nach 30 s neu initialisieren
const uint32_t WIFI_REBOOT_TIMEOUT = 600000UL;  // Neustart erst nach 10 min ohne WLAN
const uint32_t SETUP_AP_DURATION  = 60000UL;    // Setup-AP 60 s aktiv
bool fsReady               = false;
String restoreJsonBuffer   = "";
bool restoreUploadTooLarge = false;
bool otaUpdateStarted      = false;
bool otaUpdateError        = false;
const size_t MAX_RESTORE_BYTES = 24576;

// Ausgelagerte Tabs einbinden
#include "modbus_marstek.h"
#include "shelly_api.h"
#include "mqtt_handler.h"
#include "domoticz_api.h"
#include "webpages.h"

// ==================== LITTLEFS SPEICHERN & LADEN ====================
void initDefaults() {
  for (int i = 0; i < MAX_DEVICES; i++) {
    devs[i].active         = false;
    devs[i].name           = "Gerät " + String(i + 1);
    devs[i].model          = "gen2_1ch";
    devs[i].ip             = "";
    devs[i].invSerial      = "";
    devs[i].mqttTopic      = "";
    devs[i].domoTransport  = "http";
    devs[i].user           = "admin";
    devs[i].pass           = "";
    devs[i].invertSign     = false;
    devs[i].colorMode      = 0;

    devs[i].idxSw1         = 0;
    devs[i].idxSw2         = 0;
    devs[i].idxSw3         = 0;
    devs[i].idxSw4         = 0;
    devs[i].idxPwr1        = 0;
    devs[i].idxCnt1        = 0;
    devs[i].idxPwr2        = 0;
    devs[i].idxCnt2        = 0;
    devs[i].idxPwr3        = 0;
    devs[i].idxCnt3        = 0;
    devs[i].idxPwr4        = 0;
    devs[i].idxCnt4        = 0;
    devs[i].idxL1          = 0;
    devs[i].idxL2          = 0;
    devs[i].idxL3          = 0;
    devs[i].idxVolt        = 0;
    devs[i].idxCurr        = 0;
    devs[i].idxTemp        = 0;
    devs[i].idxSoc         = 0;

    devs[i].online         = false;
    devs[i].statusTxt      = "Warte auf Abfrage...";
    devs[i].lastMqttMsg    = 0;
    devs[i].state1         = false;
    devs[i].state2         = false;
    devs[i].state3         = false;
    devs[i].state4         = false;
    devs[i].power1         = 0;
    devs[i].energy1        = 0;
    devs[i].power2         = 0;
    devs[i].energy2        = 0;
    devs[i].power3         = 0;
    devs[i].energy3        = 0;
    devs[i].power4         = 0;
    devs[i].energy4        = 0;
    devs[i].l1             = 0;
    devs[i].l2             = 0;
    devs[i].l3             = 0;
    devs[i].voltage        = 0;
    devs[i].current        = 0;
    devs[i].temp           = -99;
    devs[i].soc            = -1;
  }
}

void buildConfigJson(DynamicJsonDocument& doc, bool includePasswords) {
  doc["espIp"]    = WiFi.localIP().toString();
  doc["host"]     = hostName;
  doc["ssid"]     = wifiSsid;
  if (includePasswords) doc["pass"] = wifiPass;
  doc["useStat"]  = useStaticIp;
  doc["stIp"]     = staticIpStr;
  doc["gw"]       = gatewayStr;
  doc["sn"]       = subnetStr;
  doc["dns"]      = dnsStr;

  doc["domoIp"]   = domoIp;
  doc["domoPort"] = domoPort;
  doc["domoUser"] = domoUser;
  if (includePasswords) doc["domoPass"] = domoPass;
  doc["domoTransport"] = domoTransport;
  doc["domoMqttIp"] = domoMqttIp;
  doc["domoMqttPort"] = domoMqttPort;
  doc["domoMqttUser"] = domoMqttUser;
  if (includePasswords) doc["domoMqttPass"] = domoMqttPass;
  if (includePasswords) doc["adminPass"] = adminPass;
  doc["pollIntv"] = pollInterval / 1000;
  doc["domoIntv"] = domoInterval / 1000;

  JsonArray arr = doc.createNestedArray("devices");
  for (int i = 0; i < MAX_DEVICES; i++) {
    JsonObject obj = arr.createNestedObject();
    obj["act"]  = devs[i].active;
    obj["name"] = devs[i].name;
    obj["mod"]  = devs[i].model;
    obj["ip"]   = devs[i].ip;
    obj["ser"]  = devs[i].invSerial;
    obj["mqt"]  = devs[i].mqttTopic;
    obj["dt"]   = devs[i].domoTransport;
    obj["usr"]  = devs[i].user;
    if (includePasswords) obj["pwd"] = devs[i].pass;
    obj["inv"]  = devs[i].invertSign;
    obj["cm"]   = devs[i].colorMode;

    obj["sw1"]  = devs[i].idxSw1;
    obj["sw2"]  = devs[i].idxSw2;
    obj["sw3"]  = devs[i].idxSw3;
    obj["sw4"]  = devs[i].idxSw4;
    obj["pw1"]  = devs[i].idxPwr1;
    obj["cn1"]  = devs[i].idxCnt1;
    obj["pw2"]  = devs[i].idxPwr2;
    obj["cn2"]  = devs[i].idxCnt2;
    obj["pw3"]  = devs[i].idxPwr3;
    obj["cn3"]  = devs[i].idxCnt3;
    obj["pw4"]  = devs[i].idxPwr4;
    obj["cn4"]  = devs[i].idxCnt4;
    obj["l1"]   = devs[i].idxL1;
    obj["l2"]   = devs[i].idxL2;
    obj["l3"]   = devs[i].idxL3;
    obj["vlt"]  = devs[i].idxVolt;
    obj["cur"]  = devs[i].idxCurr;
    obj["tmp"]  = devs[i].idxTemp;
    obj["soc"]  = devs[i].idxSoc;
  }
}

bool saveAllConfigToFS() {
  if (!fsReady) {
    fsReady = LittleFS.begin(false);
    if (!fsReady) return false;
  }

  DynamicJsonDocument doc(16384);
  buildConfigJson(doc, true);

  const char* tempFile = "/config.tmp";
  File f = LittleFS.open(tempFile, "w");
  if (!f) {
    Serial.println("[FS] Temporaere Config-Datei kann nicht geoeffnet werden!");
    return false;
  }

  size_t written = serializeJson(doc, f);
  f.flush();
  bool writeOk = (written > 10 && written == f.size());
  f.close();
  if (!writeOk) {
    LittleFS.remove(tempFile);
    Serial.println("[FS] Config unvollstaendig geschrieben!");
    return false;
  }

  // Erst nach erfolgreichem Schreiben die bisherige Konfiguration ersetzen.
  LittleFS.remove("/config.bak");
  if (LittleFS.exists(CONFIG_FILE)) LittleFS.rename(CONFIG_FILE, "/config.bak");
  if (!LittleFS.rename(tempFile, CONFIG_FILE)) {
    if (LittleFS.exists("/config.bak")) LittleFS.rename("/config.bak", CONFIG_FILE);
    LittleFS.remove(tempFile);
    Serial.println("[FS] Config-Austausch fehlgeschlagen!");
    return false;
  }
  LittleFS.remove("/config.bak");
  Serial.println("[FS] /config.json gespeichert (" + String(written) + " Bytes)");
  return true;
}

bool applyConfigFromJson(const String& jsonStr) {
  DynamicJsonDocument doc(16384);
  DeserializationError err = deserializeJson(doc, jsonStr);
  if (err || !doc.containsKey("devices")) {
    return false;
  }

  if (doc.containsKey("host"))     hostName     = doc["host"].as<String>();
  if (doc.containsKey("ssid"))     wifiSsid     = doc["ssid"].as<String>();
  if (doc.containsKey("pass"))     wifiPass     = doc["pass"].as<String>();
  if (doc.containsKey("useStat"))  useStaticIp  = doc["useStat"].as<bool>();
  if (doc.containsKey("stIp"))     staticIpStr  = doc["stIp"].as<String>();
  if (doc.containsKey("gw"))       gatewayStr   = doc["gw"].as<String>();
  if (doc.containsKey("sn"))       subnetStr    = doc["sn"].as<String>();
  if (doc.containsKey("dns"))      dnsStr       = doc["dns"].as<String>();

  if (doc.containsKey("domoIp"))   domoIp       = doc["domoIp"].as<String>();
  if (doc.containsKey("domoPort")) domoPort     = doc["domoPort"].as<uint16_t>();
  if (doc.containsKey("domoUser")) domoUser     = doc["domoUser"].as<String>();
  if (doc.containsKey("domoPass")) domoPass     = doc["domoPass"].as<String>();
  if (doc.containsKey("domoTransport")) {
    String transport = doc["domoTransport"].as<String>();
    if (transport == "http" || transport == "mqtt") domoTransport = transport;
  }
  if (doc.containsKey("domoMqttIp"))   domoMqttIp   = doc["domoMqttIp"].as<String>();
  if (doc.containsKey("domoMqttPort")) domoMqttPort = doc["domoMqttPort"].as<uint16_t>();
  if (doc.containsKey("domoMqttUser")) domoMqttUser = doc["domoMqttUser"].as<String>();
  if (doc.containsKey("domoMqttPass")) domoMqttPass = doc["domoMqttPass"].as<String>();
  if (doc.containsKey("adminPass")) { String ap = doc["adminPass"].as<String>(); if (ap.length() > 0) adminPass = ap; }
  if (doc.containsKey("pollIntv")) pollInterval = (uint32_t)constrain(doc["pollIntv"].as<int>(), 2, 3600) * 1000;
  if (doc.containsKey("domoIntv")) domoInterval = (uint32_t)constrain(doc["domoIntv"].as<int>(), 3, 3600) * 1000;

  JsonArray arr = doc["devices"].as<JsonArray>();
  for (int i = 0; i < MAX_DEVICES && i < (int)arr.size(); i++) {
    JsonObject obj = arr[i];
    devs[i].active     = obj["act"] | false;
    devs[i].name       = obj["name"] | String("Gerät " + String(i + 1));
    devs[i].model      = obj["mod"] | "gen2_1ch";
    devs[i].ip         = obj["ip"] | "";
    devs[i].invSerial  = obj["ser"] | "";
    devs[i].mqttTopic  = obj["mqt"] | "";
    String transport = obj["dt"] | domoTransport;
    devs[i].domoTransport = (transport == "mqtt") ? "mqtt" : "http";
    devs[i].user       = obj["usr"] | "admin";
    if (obj.containsKey("pwd")) devs[i].pass = obj["pwd"].as<String>();
    devs[i].invertSign = obj["inv"] | false;
    devs[i].colorMode  = obj["cm"] | (obj["col"] | 0);

    devs[i].idxSw1     = obj["sw1"] | 0;
    devs[i].idxSw2     = obj["sw2"] | 0;
    devs[i].idxSw3     = obj["sw3"] | 0;
    devs[i].idxSw4     = obj["sw4"] | 0;
    devs[i].idxPwr1    = obj["pw1"] | 0;
    devs[i].idxCnt1    = obj["cn1"] | 0;
    devs[i].idxPwr2    = obj["pw2"] | 0;
    devs[i].idxCnt2    = obj["cn2"] | 0;
    devs[i].idxPwr3    = obj["pw3"] | 0;
    devs[i].idxCnt3    = obj["cn3"] | 0;
    devs[i].idxPwr4    = obj["pw4"] | 0;
    devs[i].idxCnt4    = obj["cn4"] | 0;
    devs[i].idxL1      = obj["l1"] | 0;
    devs[i].idxL2      = obj["l2"] | 0;
    devs[i].idxL3      = obj["l3"] | 0;
    devs[i].idxVolt    = obj["vlt"] | 0;
    devs[i].idxCurr    = obj["cur"] | 0;
    devs[i].idxTemp    = obj["tmp"] | 0;
    devs[i].idxSoc     = obj["soc"] | 0;
  }

  return true;
}

void loadAllConfigFromFS() {
  initDefaults();
  fsReady = LittleFS.begin(false);
  if (!fsReady) {
    Serial.println("[FS] LittleFS Mount fehlgeschlagen!");
    return;
  }

  if (!LittleFS.exists(CONFIG_FILE) && LittleFS.exists("/config.bak")) {
    Serial.println("[FS] Stelle /config.json aus /config.bak wieder her.");
    LittleFS.rename("/config.bak", CONFIG_FILE);
  }

  if (!LittleFS.exists(CONFIG_FILE)) {
    Serial.println("[FS] Keine /config.json gefunden -> erstelle Standarddatei.");
    saveAllConfigToFS();
    return;
  }

  File f = LittleFS.open(CONFIG_FILE, "r");
  if (!f) {
    Serial.println("[FS] Fehler beim Lesen von /config.json!");
    return;
  }

  String content = f.readString();
  f.close();

  if (applyConfigFromJson(content)) {
    Serial.println("[FS] /config.json erfolgreich geladen.");
  } else {
    Serial.println("[FS] /config.json ungueltig -> Datei bleibt zur Diagnose erhalten; Standardwerte nur im RAM.");
  }
}

// ==================== WEBSERVER HANDLER ====================
bool hasAdminSession() {
  if (adminSessionToken.length() == 0) return false;
  String cookie = server.header("Cookie");
  String needle = String(authCookieName) + "=";
  int pos = cookie.indexOf(needle);
  if (pos < 0) return false;
  int start = pos + needle.length();
  int end = cookie.indexOf(';', start);
  String value = (end < 0) ? cookie.substring(start) : cookie.substring(start, end);
  value.trim();
  return value == adminSessionToken;
}

bool requireAdmin() {
  if (hasAdminSession()) return true;
  server.sendHeader("Location", "/login");
  server.sendHeader("Cache-Control", "no-store");
  server.send(302, "text/plain", "Anmeldung erforderlich");
  return false;
}

void handleLoginPage() {
  const char* page = R"rawliteral(<!doctype html><html lang="de"><head><meta charset="utf-8">
  <meta name="viewport" content="width=device-width,initial-scale=1"><title>Shelly Bridge Anmeldung</title>
  <style>body{font-family:Arial,sans-serif;background:#f2f4f7;margin:0;padding:24px}
  .box{max-width:360px;margin:10vh auto;background:white;padding:24px;border-radius:12px;box-shadow:0 2px 12px #0002}
  h2{margin-top:0}input,button{box-sizing:border-box;width:100%;padding:12px;margin-top:12px;font-size:16px}
  button{background:#1976d2;color:white;border:0;border-radius:6px;cursor:pointer}
  #err{color:#c62828;display:none}</style></head><body><div class="box">
  <h2>Shelly Bridge</h2><p>Bitte Passwort eingeben</p>
  <form method="POST" action="/login"><input type="password" name="password" placeholder="Passwort" required autofocus>
  <button type="submit">Anmelden</button></form><p id="err">Passwort falsch.</p></div></body></html>)rawliteral";
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/html; charset=utf-8", page);
}

void handleLogin() {
  if (!server.hasArg("password") || server.arg("password") != adminPass) {
    server.sendHeader("Cache-Control", "no-store");
    server.send(401, "text/html; charset=utf-8",
      "<meta charset='utf-8'><h3>Passwort falsch</h3><a href='/login'>Erneut versuchen</a>");
    return;
  }
  char token[33];
  snprintf(token, sizeof(token), "%08lx%08lx%08lx%08lx",
    (unsigned long)esp_random(), (unsigned long)esp_random(),
    (unsigned long)esp_random(), (unsigned long)esp_random());
  adminSessionToken = String(token);
  server.sendHeader("Set-Cookie", String(authCookieName) + "=" + adminSessionToken + "; Path=/; Max-Age=28800; HttpOnly; SameSite=Strict");
  server.sendHeader("Location", "/config");
  server.sendHeader("Cache-Control", "no-store");
  server.send(303, "text/plain", "OK");
}

void handleLogout() {
  adminSessionToken = "";
  server.sendHeader("Set-Cookie", String(authCookieName) + "=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
  server.sendHeader("Location", "/login");
  server.send(303, "text/plain", "Abgemeldet");
}

String getUptimeText() {
  uint64_t totalSeconds = millis() / 1000ULL;
  uint32_t days = totalSeconds / 86400ULL;
  uint8_t hours = (totalSeconds / 3600ULL) % 24;
  uint8_t minutes = (totalSeconds / 60ULL) % 60;
  uint8_t seconds = totalSeconds % 60;
  char buf[48];
  snprintf(buf, sizeof(buf), "%lu Tage %02u:%02u:%02u",
    (unsigned long)days, hours, minutes, seconds);
  return String(buf);
}

const char* getResetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "Power-On / Einschalten";
    case ESP_RST_EXT:       return "Externer Reset";
    case ESP_RST_SW:        return "Software-Neustart";
    case ESP_RST_PANIC:     return "Panic / Absturz";
    case ESP_RST_INT_WDT:   return "Interrupt Watchdog";
    case ESP_RST_TASK_WDT:  return "Task Watchdog";
    case ESP_RST_WDT:       return "Watchdog";
    case ESP_RST_DEEPSLEEP: return "Deep Sleep";
    case ESP_RST_BROWNOUT:  return "Brownout / Unterspannung";
    case ESP_RST_SDIO:      return "SDIO Reset";
    default:                return "Unbekannt";
  }
}

void handleSystemStatus() {
  if (!requireAdmin()) return;
  DynamicJsonDocument doc(512);
  doc["uptime"] = getUptimeText();
  doc["rebootReason"] = getResetReasonText();
  String output;
  serializeJson(doc, output);
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", output);
}

void handleRoot() {
  server.send(200, "text/html", index_html);
}

void handleConfig() {
  if (!requireAdmin()) return;
  server.send(200, "text/html", config_html);
}

void handleData() {
  DynamicJsonDocument doc(16384);
  doc["espIp"] = WiFi.localIP().toString();
  doc["domoIp"] = domoIp;
  doc["domoStatus"] = lastDomoStatus;
  JsonArray arr = doc.createNestedArray("devices");

  for (int i = 0; i < MAX_DEVICES; i++) {
    JsonObject obj = arr.createNestedObject();
    obj["slot"]    = i + 1;
    obj["active"]  = devs[i].active;
    obj["name"]    = devs[i].name;
    obj["model"]   = devs[i].model;
    obj["ip"]      = devs[i].ip;
    obj["ser"]     = devs[i].invSerial;
    obj["mqt"]     = devs[i].mqttTopic;
    obj["cm"]      = devs[i].colorMode;
    obj["online"]  = devs[i].online;
    obj["status"]  = devs[i].statusTxt;
    obj["st1"]     = devs[i].state1;
    obj["st2"]     = devs[i].state2;
    obj["st3"]     = devs[i].state3;
    obj["st4"]     = devs[i].state4;
    obj["pw1"]     = round(devs[i].power1 * 10.0) / 10.0;
    obj["en1"]     = round(devs[i].energy1);
    obj["pw2"]     = round(devs[i].power2 * 10.0) / 10.0;
    obj["en2"]     = round(devs[i].energy2);
    obj["pw3"]     = round(devs[i].power3 * 10.0) / 10.0;
    obj["en3"]     = round(devs[i].energy3);
    obj["pw4"]     = round(devs[i].power4 * 10.0) / 10.0;
    obj["en4"]     = round(devs[i].energy4);
    obj["l1"]      = round(devs[i].l1);
    obj["l2"]      = round(devs[i].l2);
    obj["l3"]      = round(devs[i].l3);
    obj["volt"]    = round(devs[i].voltage * 10.0) / 10.0;
    obj["curr"]    = round(devs[i].current * 100.0) / 100.0;
    obj["temp"]    = round(devs[i].temp * 10.0) / 10.0;
    obj["soc"]     = devs[i].soc;
  }

  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleGetConfig() {
  if (!requireAdmin()) return;
  DynamicJsonDocument doc(16384);
  buildConfigJson(doc, false);
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

void handleBackup() {
  if (!requireAdmin()) return;
  DynamicJsonDocument doc(16384);
  buildConfigJson(doc, true);
  String out;
  serializeJsonPretty(doc, out);
  server.sendHeader("Content-Disposition", "attachment; filename=\"shelly-bridge-backup.json\"");
  server.send(200, "application/json", out);
}

// Marstek CT-Modus Reset per Modbus TCP: /marstek_reset?slot=1
void handleMarstekReset() {
  if (!requireAdmin()) return;
  if (!server.hasArg("slot")) {
    server.send(400, "text/plain", "Slot fehlt");
    return;
  }
  int slot = server.arg("slot").toInt() - 1;
  if (slot < 0 || slot >= MAX_DEVICES) {
    server.send(400, "text/plain", "Ungueltiger Slot");
    return;
  }

  String msgOut = "";
  if (resetMarstekCtMode(slot, msgOut)) {
    server.send(200, "text/plain", msgOut);
  } else {
    server.send(500, "text/plain", msgOut);
  }
}

// Domoticz HTTP action; MQTT-configured devices are switched via domoticz/out.
void processSwitchCommand(bool fromLocalUi) {
  if (!server.hasArg("slot") || !server.hasArg("cmd")) {
    server.send(400, "text/plain", "Missing slot or cmd");
    return;
  }

  int slot = server.arg("slot").toInt() - 1;
  int ch   = server.hasArg("ch") ? server.arg("ch").toInt() : 0;
  String cmd = server.arg("cmd");
  cmd.toLowerCase();

  if (slot < 0 || slot >= MAX_DEVICES || ch < 0 || ch > 3) {
    server.send(400, "text/plain", "Invalid slot or channel");
    return;
  }

  bool turnOn;
  if (cmd == "on" || cmd == "1" || cmd == "true") {
    turnOn = true;
  } else if (cmd == "off" || cmd == "0" || cmd == "false") {
    turnOn = false;
  } else if (cmd == "toggle") {
    if (ch == 0) turnOn = !devs[slot].state1;
    else if (ch == 1) turnOn = !devs[slot].state2;
    else if (ch == 2) turnOn = !devs[slot].state3;
    else turnOn = !devs[slot].state4;
  } else {
    server.send(400, "text/plain", "Invalid cmd (use on/off/toggle)");
    return;
  }

  if (!devs[slot].active) {
    server.send(409, "text/plain", "Device slot is inactive");
    return;
  }
  if (!fromLocalUi && devs[slot].domoTransport != "http") {
    server.send(409, "text/plain", "Use MQTT domoticz/out for this device");
    return;
  }

  bool oldState = ch == 0 ? devs[slot].state1 :
      ch == 1 ? devs[slot].state2 :
      ch == 2 ? devs[slot].state3 : devs[slot].state4;
  bool ok = switchShellyDevice(slot, ch, turnOn);
  if (ok) {
    if (ch == 0) devs[slot].state1 = turnOn;
    else if (ch == 1) devs[slot].state2 = turnOn;
    else if (ch == 2) devs[slot].state3 = turnOn;
    else devs[slot].state4 = turnOn;
    if (fromLocalUi && oldState != turnOn) {
      int idx = ch == 0 ? devs[slot].idxSw1 :
          ch == 1 ? devs[slot].idxSw2 :
          ch == 2 ? devs[slot].idxSw3 : devs[slot].idxSw4;
      sendDomoSwitch(slot, ch, idx, turnOn);
    } else if (!fromLocalUi) {
      int idx = ch == 0 ? devs[slot].idxSw1 :
          ch == 1 ? devs[slot].idxSw2 :
          ch == 2 ? devs[slot].idxSw3 : devs[slot].idxSw4;
      recordDomoSwitchState(slot, ch, idx, turnOn);
    }
    nextPollDue[slot] = millis() + max((uint32_t)3000, pollInterval);
    server.send(200, "text/plain", "OK");
  } else {
    server.send(500, "text/plain", "Switch failed");
  }
}

void handleSwitch() {
  processSwitchCommand(false);
}

void handleLocalSwitch() {
  processSwitchCommand(true);
}

void handleSaveDevice() {
  if (!requireAdmin()) return;
  if (!server.hasArg("slot")) {
    server.send(400, "text/plain", "Missing slot");
    return;
  }
  int i = server.arg("slot").toInt() - 1;
  if (i < 0 || i >= MAX_DEVICES) {
    server.send(400, "text/plain", "Invalid slot");
    return;
  }
  if (server.hasArg("dt") && server.arg("dt") != "http" && server.arg("dt") != "mqtt") {
    server.send(400, "text/plain", "Invalid device Domoticz transport");
    return;
  }

  bool switchConfigChanged =
      (server.hasArg("act") && ((server.arg("act") == "1") != devs[i].active)) ||
      (server.hasArg("dt") && server.arg("dt") != devs[i].domoTransport) ||
      (server.hasArg("sw1") && server.arg("sw1").toInt() != devs[i].idxSw1) ||
      (server.hasArg("sw2") && server.arg("sw2").toInt() != devs[i].idxSw2) ||
      (server.hasArg("sw3") && server.arg("sw3").toInt() != devs[i].idxSw3) ||
      (server.hasArg("sw4") && server.arg("sw4").toInt() != devs[i].idxSw4);

  if (server.hasArg("act"))  devs[i].active = (server.arg("act") == "1");
  if (server.hasArg("name")) { devs[i].name = server.arg("name"); devs[i].name.trim(); }
  if (server.hasArg("mod"))  devs[i].model  = server.arg("mod");
  if (server.hasArg("ip"))   { devs[i].ip   = server.arg("ip"); devs[i].ip.trim(); }
  if (server.hasArg("ser"))  { devs[i].invSerial = server.arg("ser"); devs[i].invSerial.trim(); }
  if (server.hasArg("mqt"))  { devs[i].mqttTopic = server.arg("mqt"); devs[i].mqttTopic.trim(); }
  if (server.hasArg("dt")) {
    devs[i].domoTransport = server.arg("dt");
    nextDomoMqttConnectAttempt = 0;
  }
  if (server.hasArg("usr"))  { devs[i].user = server.arg("usr"); devs[i].user.trim(); }
  if (server.hasArg("pwd")) {
    String p = server.arg("pwd");
    if (p == "-") devs[i].pass = "";
    else if (p.length() > 0) devs[i].pass = p;
  }
  if (server.hasArg("inv"))  devs[i].invertSign = (server.arg("inv") == "1");
  if (server.hasArg("cm"))   devs[i].colorMode  = constrain(server.arg("cm").toInt(), 0, 2);
  else if (server.hasArg("col")) devs[i].colorMode = constrain(server.arg("col").toInt(), 0, 2);

  if (server.hasArg("sw1")) devs[i].idxSw1  = server.arg("sw1").toInt();
  if (server.hasArg("sw2")) devs[i].idxSw2  = server.arg("sw2").toInt();
  if (server.hasArg("sw3")) devs[i].idxSw3  = server.arg("sw3").toInt();
  if (server.hasArg("sw4")) devs[i].idxSw4  = server.arg("sw4").toInt();
  if (server.hasArg("pw1")) devs[i].idxPwr1 = server.arg("pw1").toInt();
  if (server.hasArg("cn1")) devs[i].idxCnt1 = server.arg("cn1").toInt();
  if (server.hasArg("pw2")) devs[i].idxPwr2 = server.arg("pw2").toInt();
  if (server.hasArg("cn2")) devs[i].idxCnt2 = server.arg("cn2").toInt();
  if (server.hasArg("pw3")) devs[i].idxPwr3 = server.arg("pw3").toInt();
  if (server.hasArg("cn3")) devs[i].idxCnt3 = server.arg("cn3").toInt();
  if (server.hasArg("pw4")) devs[i].idxPwr4 = server.arg("pw4").toInt();
  if (server.hasArg("cn4")) devs[i].idxCnt4 = server.arg("cn4").toInt();
  if (server.hasArg("l1"))  devs[i].idxL1   = server.arg("l1").toInt();
  if (server.hasArg("l2"))  devs[i].idxL2   = server.arg("l2").toInt();
  if (server.hasArg("l3"))  devs[i].idxL3   = server.arg("l3").toInt();
  if (server.hasArg("vlt")) devs[i].idxVolt = server.arg("vlt").toInt();
  if (server.hasArg("cur")) devs[i].idxCurr = server.arg("cur").toInt();
  if (server.hasArg("tmp")) devs[i].idxTemp = server.arg("tmp").toInt();
  if (server.hasArg("soc")) devs[i].idxSoc  = server.arg("soc").toInt();

  if (switchConfigChanged) invalidateDomoSwitchCache(i);
  bool saved = saveAllConfigToFS();
  if (devs[i].active) {
    pollSingleDevice(i);
    sendDeviceToDomoticz(i);
  }
  if (saved) {
    server.send(200, "text/plain", "Saved");
  } else {
    server.send(500, "text/plain", "FS Write Error");
  }
}

void handleSaveDomo() {
  if (!requireAdmin()) return;
  bool domoTargetChanged = server.hasArg("domoTransport") &&
      server.arg("domoTransport") != domoTransport;
  if (server.hasArg("domoIp")) {
    String value = server.arg("domoIp");
    value.trim();
    domoTargetChanged = domoTargetChanged || value != domoIp;
  }
  if (server.hasArg("domoPort")) {
    int value = server.arg("domoPort").toInt();
    domoTargetChanged = domoTargetChanged || (value > 0 && value <= 65535 && value != domoPort);
  }
  if (server.hasArg("domoUser")) {
    String value = server.arg("domoUser");
    value.trim();
    domoTargetChanged = domoTargetChanged || value != domoUser;
  }
  if (server.hasArg("domoPass")) {
    String value = server.arg("domoPass");
    domoTargetChanged = domoTargetChanged ||
        (value == "-" ? domoPass.length() > 0 : value.length() > 0 && value != domoPass);
  }
  if (server.hasArg("domoMqttIp")) {
    String value = server.arg("domoMqttIp");
    value.trim();
    domoTargetChanged = domoTargetChanged || value != domoMqttIp;
  }
  if (server.hasArg("domoMqttPort")) {
    int value = server.arg("domoMqttPort").toInt();
    domoTargetChanged = domoTargetChanged ||
        (value > 0 && value <= 65535 && value != domoMqttPort);
  }
  if (server.hasArg("domoMqttUser")) {
    String value = server.arg("domoMqttUser");
    value.trim();
    domoTargetChanged = domoTargetChanged || value != domoMqttUser;
  }
  if (server.hasArg("domoMqttPass")) {
    String value = server.arg("domoMqttPass");
    domoTargetChanged = domoTargetChanged ||
        (value == "-" ? domoMqttPass.length() > 0 :
         value.length() > 0 && value != domoMqttPass);
  }

  if (server.hasArg("domoTransport")) {
    String transport = server.arg("domoTransport");
    if (transport != "http" && transport != "mqtt") {
      server.send(400, "text/plain", "Invalid Domoticz transport");
      return;
    }
    domoTransport = transport;
  }
  if (server.hasArg("domoIp")) {
    domoIp = server.arg("domoIp");
    domoIp.trim();
  }
  if (server.hasArg("domoPort")) {
    int p = server.arg("domoPort").toInt();
    if (p > 0 && p <= 65535) {
      domoPort = (uint16_t)p;
    }
  }
  if (server.hasArg("domoMqttIp")) {
    domoMqttIp = server.arg("domoMqttIp");
    domoMqttIp.trim();
  }
  if (server.hasArg("domoMqttPort")) {
    int p = server.arg("domoMqttPort").toInt();
    if (p > 0 && p <= 65535) {
      domoMqttPort = (uint16_t)p;
    }
  }
  if (server.hasArg("domoUser")) {
    domoUser = server.arg("domoUser");
    domoUser.trim();
  }
  if (server.hasArg("domoPass")) {
    String p = server.arg("domoPass");
    if (p == "-") {
      domoPass = "";
    } else if (p.length() > 0) {
      domoPass = p;
    }
  }
  if (server.hasArg("domoMqttUser")) {
    domoMqttUser = server.arg("domoMqttUser");
    domoMqttUser.trim();
  }
  if (server.hasArg("domoMqttPass")) {
    String p = server.arg("domoMqttPass");
    if (p == "-") {
      domoMqttPass = "";
    } else if (p.length() > 0) {
      domoMqttPass = p;
    }
  }
  if (server.hasArg("pollIntv")) {
    int sec = constrain(server.arg("pollIntv").toInt(), 2, 3600);
    pollInterval = (uint32_t)sec * 1000;
  }
  if (server.hasArg("domoIntv")) {
    int sec = constrain(server.arg("domoIntv").toInt(), 3, 3600);
    domoInterval = (uint32_t)sec * 1000;
  }

  if (saveAllConfigToFS()) {
    if (domoTargetChanged) invalidateAllDomoSwitchCaches();
    configureDomoticzMqtt();
    server.send(200, "text/plain", "Saved");
  } else {
    server.send(500, "text/plain", "FS Write Error");
  }
}

void handleSaveAdmin() {
  if (!requireAdmin()) return;
  if (!server.hasArg("adminPass")) {
    server.send(400, "text/plain", "Passwort fehlt");
    return;
  }
  String p = server.arg("adminPass");
  p.trim();
  if (p.length() < 8 || p.length() > 64) {
    server.send(400, "text/plain", "Passwort muss 8 bis 64 Zeichen lang sein");
    return;
  }
  adminPass = p;
  if (saveAllConfigToFS()) server.send(200, "text/plain", "Saved");
  else server.send(500, "text/plain", "FS Write Error");
}

void handleSaveNet() {
  if (!requireAdmin()) return;
  if (server.hasArg("host")) {
    hostName = server.arg("host");
    hostName.trim();
    if (hostName.length() == 0) hostName = "shelly-bridge";
  }
  if (server.hasArg("ssid")) {
    wifiSsid = server.arg("ssid");
    wifiSsid.trim();
  }
  if (server.hasArg("pass")) {
    String p = server.arg("pass");
    if (p.length() > 0) {
      wifiPass = p;
    }
  }
  if (server.hasArg("useStat")) {
    useStaticIp = (server.arg("useStat") == "1");
  }
  if (server.hasArg("stIp")) { staticIpStr = server.arg("stIp"); staticIpStr.trim(); }
  if (server.hasArg("gw"))   { gatewayStr  = server.arg("gw");   gatewayStr.trim(); }
  if (server.hasArg("sn"))   { subnetStr   = server.arg("sn");   subnetStr.trim(); }
  if (server.hasArg("dns"))  { dnsStr      = server.arg("dns");  dnsStr.trim(); }

  saveAllConfigToFS();

  server.send(200, "text/plain", "Restarting");
  delay(1000);
  ESP.restart();
}

void handleReboot() {
  if (!requireAdmin()) return;
  server.send(200, "text/plain", "Restarting");
  delay(1000);
  ESP.restart();
}

// ==================== WLAN-WIEDERHERSTELLUNG ====================
void applyWifiNetworkConfig() {
  if (useStaticIp) {
    IPAddress ip, gw, sn, dns;
    if (ip.fromString(staticIpStr) && gw.fromString(gatewayStr) &&
        sn.fromString(subnetStr)) {
      if (!dns.fromString(dnsStr)) dns = gw;
      WiFi.config(ip, gw, sn, dns);
    }
  } else {
    WiFi.config(INADDR_NONE, INADDR_NONE, INADDR_NONE);
  }
}

void startSetupAp() {
  if (apModeActive) return;
  // AP + Station gleichzeitig: Router-Verbindungsversuche laufen weiter.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("Shelly-Bridge-Setup");
  apModeActive = true;
  apStartTime = millis();
  Serial.println("WLAN nicht erreichbar: Setup-AP fuer 60 Sekunden gestartet.");
}

void stopSetupAp() {
  if (!apModeActive) return;
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apModeActive = false;
  Serial.println("Setup-AP beendet.");
}

void maintainWiFi() {
  const uint32_t now = millis();
  const bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected) {
    if (!wifiWasConnected) {
      wifiWasConnected = true;
      wifiOutageStart = 0;
      Serial.print("WLAN wieder verbunden: ");
      Serial.println(WiFi.localIP());
      mdnsStarted = MDNS.begin(hostName.c_str());
    }
    if (apModeActive) stopSetupAp();
    return;
  }

  wifiWasConnected = false;
  if (wifiOutageStart == 0) wifiOutageStart = now;

  if (apModeActive && (uint32_t)(now - apStartTime) >= SETUP_AP_DURATION) {
    stopSetupAp();
  }

  // WLAN nach 30 Sekunden ohne Verbindung neu initialisieren.
  if ((uint32_t)(now - wifiOutageStart) >= WIFI_RETRY_INTERVAL &&
      (uint32_t)(now - lastWifiRetry) >= WIFI_RETRY_INTERVAL) {
    Serial.println("WLAN seit 30 s getrennt: neuer Verbindungsversuch.");
    const bool keepAp = apModeActive;
    WiFi.disconnect(false, false);
    WiFi.mode(keepAp ? WIFI_AP_STA : WIFI_STA);
    WiFi.setSleep(false);
    WiFi.setHostname(hostName.c_str());
    applyWifiNetworkConfig();
    WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());
    lastWifiRetry = now;
  }

  // Neustart erst nach 10 Minuten ununterbrochenem WLAN-Ausfall.
  if ((uint32_t)(now - wifiOutageStart) >= WIFI_REBOOT_TIMEOUT) {
    Serial.println("WLAN seit 10 Minuten nicht erreichbar: ESP32-Neustart.");
    ESP.restart();
  }
}

// ==================== SETUP & LOOP ====================
void setup() {
  Serial.begin(115200);
  loadAllConfigFromFS();
  configureDomoticzMqtt();

  const uint32_t wifiBootStart = millis();
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setHostname(hostName.c_str());
  applyWifiNetworkConfig();
  WiFi.begin(wifiSsid.c_str(), wifiPass.c_str());

  // Kurzer Startversuch; danach bei Bedarf AP parallel zur STA-Verbindung.
  while (WiFi.status() != WL_CONNECTED &&
         (uint32_t)(millis() - wifiBootStart) < 15000UL) {
    delay(250);
  }

  if (WiFi.status() == WL_CONNECTED) {
    wifiWasConnected = true;
    mdnsStarted = MDNS.begin(hostName.c_str());
  } else {
    wifiOutageStart = wifiBootStart;
    lastWifiRetry = millis();
    startSetupAp();
  }

  const char* headerKeys[] = {"Cookie"};
  server.collectHeaders(headerKeys, 1);

  server.on("/", handleRoot);
  server.on("/login", HTTP_GET, handleLoginPage);
  server.on("/login", HTTP_POST, handleLogin);
  server.on("/logout", HTTP_GET, handleLogout);
  server.on("/config", handleConfig);
  server.on("/systemstatus", HTTP_GET, handleSystemStatus);
  server.on("/data", handleData);
  server.on("/getconfig", handleGetConfig);
  server.on("/backup", HTTP_GET, handleBackup);
  server.on("/marstek_reset", HTTP_ANY, handleMarstekReset);
  server.on("/switch", HTTP_ANY, handleSwitch);
  server.on("/local_switch", HTTP_ANY, handleLocalSwitch);
  server.on("/savedev", HTTP_ANY, handleSaveDevice);
  server.on("/savedomo", HTTP_ANY, handleSaveDomo);
  server.on("/saveadmin", HTTP_ANY, handleSaveAdmin);
  server.on("/savenet", HTTP_ANY, handleSaveNet);
  server.on("/reboot", HTTP_ANY, handleReboot);

  // Konfiguration wiederherstellen (.json Upload)
  server.on("/restore", HTTP_POST, []() {
    if (!requireAdmin()) return;
    server.sendHeader("Connection", "close");
    if (!restoreUploadTooLarge && applyConfigFromJson(restoreJsonBuffer) && saveAllConfigToFS()) {
      restoreJsonBuffer = "";
      server.send(200, "text/html", "<h2>Konfiguration erfolgreich wiederhergestellt! ESP32 startet neu...</h2><meta http-equiv='refresh' content='5;url=/'>");
      delay(1000);
      ESP.restart();
    } else {
      restoreJsonBuffer = "";
      restoreUploadTooLarge = false;
      server.send(400, "text/html", "<h2>Fehler: Backup ungueltig oder groesser als 24 KB!</h2><a href='/config'>Zurueck</a>");
    }
  }, []() {
    if (!requireAdmin()) return;
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      restoreJsonBuffer = "";
      restoreUploadTooLarge = false;
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (restoreJsonBuffer.length() + upload.currentSize > MAX_RESTORE_BYTES) {
        restoreUploadTooLarge = true;
        restoreJsonBuffer = "";
      } else if (!restoreUploadTooLarge) {
        for (size_t i = 0; i < upload.currentSize; i++) restoreJsonBuffer += (char)upload.buf[i];
      }
    }
  });

  // Firmware-Update (OTA)
  server.on("/update", HTTP_POST, []() {
    if (!requireAdmin()) return;
    server.sendHeader("Connection", "close");
    if (otaUpdateError || !otaUpdateStarted || Update.hasError()) {
      server.send(500, "text/html", "<h2>Update fehlgeschlagen!</h2><a href='/config'>Zurueck</a>");
      otaUpdateStarted = false;
      otaUpdateError = false;
      return;
    }
    server.send(200, "text/html",
      "<h2>Update erfolgreich! ESP32 startet neu...</h2><meta http-equiv='refresh' content='5;url=/'>");
    delay(1000);
    ESP.restart();
  }, []() {
    if (!requireAdmin()) return;
    HTTPUpload& upload = server.upload();
    if (upload.status == UPLOAD_FILE_START) {
      otaUpdateStarted = false;
      otaUpdateError = false;
      otaUpdateStarted = Update.begin(UPDATE_SIZE_UNKNOWN);
      if (!otaUpdateStarted) otaUpdateError = true;
    } else if (upload.status == UPLOAD_FILE_WRITE) {
      if (otaUpdateStarted) {
        size_t written = Update.write(upload.buf, upload.currentSize);
        if (written != upload.currentSize) otaUpdateError = true;
      }
    } else if (upload.status == UPLOAD_FILE_END) {
      if (otaUpdateStarted && !otaUpdateError) {
        otaUpdateStarted = Update.end(true);
        if (!otaUpdateStarted) otaUpdateError = true;
      }
    }
  });

  server.begin();

  // Lokalen MQTT-Broker für Zamel MEW-01 starten (Port 1883)
  mqttServer.subscribe("#", [](const char* topic, const char* payload) {
    if (topic && payload) {
      handleZamelMqttMessage(String(topic), String(payload));
    }
  });
  mqttServer.begin();
}

void loop() {
  maintainWiFi();
  server.handleClient();
  mqttServer.loop();
  if (WiFi.status() != WL_CONNECTED) {
    if (domoMqttClient.connected()) domoMqttClient.loop();
    return;
  }
  maintainDomoticzMqtt();

  // Jedes aktive Gerät erhält sein eigenes vollständiges Abfrageintervall.
  // Pro loop-Durchlauf wird höchstens ein Gerät abgefragt, damit Web/MQTT bedient bleiben.
  uint32_t now = millis();
  for (int n = 0; n < MAX_DEVICES; n++) {
    int idx = (currentPollIdx + n) % MAX_DEVICES;
    if (!devs[idx].active) continue;
    if ((int32_t)(now - nextPollDue[idx]) >= 0) {
      nextPollDue[idx] = now + max((uint32_t)2000, pollInterval);
      currentPollIdx = (idx + 1) % MAX_DEVICES;
      bool oldState1 = devs[idx].state1;
      bool oldState2 = devs[idx].state2;
      bool oldState3 = devs[idx].state3;
      bool oldState4 = devs[idx].state4;
      pollSingleDevice(idx);
      bool stateChanged = oldState1 != devs[idx].state1 ||
          oldState2 != devs[idx].state2 ||
          oldState3 != devs[idx].state3 ||
          oldState4 != devs[idx].state4;
      if (stateChanged && devs[idx].online) {
        sendDeviceSwitchesToDomoticz(idx);
      }
      break;
    }
  }

  // Domoticz-Sendeintervall ebenfalls je Gerät, nicht als globale Slot-Schrittzeit.
  now = millis();
  for (int n = 0; n < MAX_DEVICES; n++) {
    int idx = (currentDomoIdx + n) % MAX_DEVICES;
    if (!devs[idx].active || !devs[idx].online) continue;
    if ((int32_t)(now - nextDomoDue[idx]) >= 0) {
      nextDomoDue[idx] = now + max((uint32_t)3000, domoInterval);
      currentDomoIdx = (idx + 1) % MAX_DEVICES;
      sendDeviceToDomoticz(idx);
      break;
    }
  }
}
