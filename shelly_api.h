#pragma once
// Shelly Gen1/Gen2/Gen3, OpenBeken HTTP API, switch commands and device polling.
// Marstek Modbus routines are declared in modbus_marstek.h, included before this file.

#pragma once

// Shelly API helper functions.
// Stability update: configured Digest username is honored; Modbus replies are validated.

// ==================== HELFER: SHA256 & DIGEST AUTH ====================
String sha256Hex(const String& input) {
  byte hash[32];
  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  mbedtls_md_setup(&ctx, mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), 0);
  mbedtls_md_starts(&ctx);
  mbedtls_md_update(&ctx, (const unsigned char*)input.c_str(), input.length());
  mbedtls_md_finish(&ctx, hash);
  mbedtls_md_free(&ctx);

  String out = "";
  char buf[3];
  for (int i = 0; i < 32; i++) {
    sprintf(buf, "%02x", hash[i]);
    out += buf;
  }
  return out;
}

String extractDigestParam(const String& header, const String& key) {
  String search = key + "=\"";
  int start = header.indexOf(search);
  if (start == -1) return "";
  start += search.length();
  int end = header.indexOf("\"", start);
  if (end == -1) return "";
  return header.substring(start, end);
}

// HTTP GET mit automatischer Gen1/OpenBeken (Basic) & Gen2/Gen3 (Digest) Authentifizierung
int shellyHttpGet(const String& ip, const String& uri, bool isGen2, const String& user, const String& pass, String& payloadOut) {
  String url = "http://" + ip + uri;
  WiFiClient client;
  HTTPClient http;
  http.useHTTP10(true);
  http.setReuse(false);
  http.setConnectTimeout(1000);
  http.setTimeout(1800);

  if (!http.begin(client, url)) {
    return -1;
  }
  http.addHeader("Connection", "close");

  if (pass.length() > 0 && !isGen2) {
    String u = user.length() > 0 ? user : "admin";
    http.setAuthorization(u.c_str(), pass.c_str());
  }

  const char* headerKeys[] = {"WWW-Authenticate"};
  http.collectHeaders(headerKeys, 1);

  int code = http.GET();

  if (code == 401 && pass.length() > 0 && isGen2) {
    String authHeader = http.header("WWW-Authenticate");
    http.end();
    client.stop();
    delay(20);

    if (authHeader.length() > 0) {
      String realm = extractDigestParam(authHeader, "realm");
      String nonce = extractDigestParam(authHeader, "nonce");
      String qop   = extractDigestParam(authHeader, "qop");
      if (qop.length() == 0 || qop.indexOf("auth") < 0) qop = "auth";
      else qop = "auth"; // Shelly Digest challenge: auth ist die unterstützte Variante.

      String u = user.length() > 0 ? user : "admin";
      String nc = "00000001";
      String cnonce = String(random(100000, 999999), HEX);

      String ha1 = sha256Hex(u + ":" + realm + ":" + pass);
      String ha2 = sha256Hex("GET:" + uri);
      String response = sha256Hex(ha1 + ":" + nonce + ":" + nc + ":" + cnonce + ":" + qop + ":" + ha2);

      String digestAuth = "Digest username=\"" + u + "\", realm=\"" + realm + "\", nonce=\"" + nonce +
                          "\", uri=\"" + uri + "\", qop=" + qop + ", nc=" + nc +
                          ", cnonce=\"" + cnonce + "\", response=\"" + response + "\", algorithm=SHA-256";

      WiFiClient clientAuth;
      http.useHTTP10(true);
      http.setReuse(false);
      http.setConnectTimeout(1000);
      http.setTimeout(1800);
      if (http.begin(clientAuth, url)) {
        http.addHeader("Connection", "close");
        http.addHeader("Authorization", digestAuth);
        code = http.GET();
        if (code == 200) {
          payloadOut = http.getString();
        }
      }
      http.end();
      clientAuth.stop();
      return code;
    }
  }

  if (code == 200) {
    payloadOut = http.getString();
  }
  http.end();
  client.stop();
  return code;
}

// ==================== SHELLY & OPENBEKEN SCHALTEN (DOMOTICZ -> GERÄT) ====================
bool switchShellyDevice(int i, int ch, bool turnOn) {
  if (i < 0 || i >= MAX_DEVICES || !devs[i].active || devs[i].ip.length() < 7) return false;

  String m = devs[i].model;
  int channelCount = 1;
  if (m == "gen1_2ch" || m == "gen2_2ch") channelCount = 2;
  else if (m == "gen2_3ch") channelCount = 3;
  else if (m == "gen2_4ch") channelCount = 4;
  if (ch < 0 || ch >= channelCount || (m == "openbeken" && ch != 0)) return false;
  if (m == "pro3em" || m == "3em_gen1" || m == "marstek" || m == "opendtu" || m == "opendtu_inv" || m == "zamel_mew01") return false;

  // OpenBeken (Tasmota-kompatible HTTP-API)
  if (m == "openbeken") {
    String cmd = turnOn ? "Power%20On" : "Power%20Off";
    String uri = "/cm?cmnd=" + cmd;
    String payload = "";
    int code = shellyHttpGet(devs[i].ip, uri, false, devs[i].user, devs[i].pass, payload);
    return (code == 200);
  }

  bool isGen2 = (m == "gen2_1ch" || m == "gen2_2ch" || m == "gen2_3ch" || m == "gen2_4ch");
  String stateStr = turnOn ? "true" : "false";
  String gen1Turn = turnOn ? "on" : "off";
  String uri = isGen2
    ? ("/rpc/Switch.Set?id=" + String(ch) + "&on=" + stateStr)
    : ("/relay/" + String(ch) + "?turn=" + gen1Turn);

  String payload = "";
  int code = shellyHttpGet(devs[i].ip, uri, isGen2, devs[i].user, devs[i].pass, payload);
  return (code == 200);
}

// ==================== EINZELNES GERÄT ABFRAGEN ====================
void pollSingleDevice(int i) {
  if (i < 0 || i >= MAX_DEVICES || !devs[i].active) return;

  String m = devs[i].model;

  // 0. ZAMEL MEW-01 (MQTT - TIMEOUT-ÜBERWACHUNG)
  if (m == "zamel_mew01") {
    if (devs[i].lastMqttMsg == 0) {
      devs[i].online = false;
      devs[i].statusTxt = "Warte auf MQTT...";
    } else if ((millis() - devs[i].lastMqttMsg) > 60000) {
      devs[i].online = false;
      devs[i].statusTxt = "MQTT Timeout (>60s)";
    } else {
      devs[i].online = true;
      devs[i].statusTxt = "OK (MQTT)";
    }
    return;
  }

  if (devs[i].ip.length() < 7) {
    devs[i].online = false;
    devs[i].statusTxt = "Keine IP eingetragen";
    return;
  }

  // 0B. OPENBEKEN PLUG (TASMOTA HTTP API: Status 0)
  if (m == "openbeken") {
    String payload = "";
    int code = shellyHttpGet(devs[i].ip, "/cm?cmnd=Status%200", false, devs[i].user, devs[i].pass, payload);
    if (code != 200) {
      devs[i].online = false;
      if (code < 0) devs[i].statusTxt = "Offline (" + String(code) + ")";
      else devs[i].statusTxt = (code == 401) ? "Passwort falsch (401)" : ("HTTP Fehler: " + String(code));
      return;
    }

    DynamicJsonDocument doc(4096);
    DeserializationError err = deserializeJson(doc, payload);
    if (err) {
      devs[i].online = false;
      devs[i].statusTxt = String("JSON: ") + err.c_str();
      return;
    }

    // Relais-Zustand aus Status.Power (Bitmaske 1/0) oder StatusSTS.POWER ("ON"/"OFF")
    if (doc["StatusSTS"].containsKey("POWER")) {
      String pStr = doc["StatusSTS"]["POWER"].as<String>();
      devs[i].state1 = (pStr.equalsIgnoreCase("ON") || pStr == "1");
    } else if (doc["Status"].containsKey("Power")) {
      devs[i].state1 = ((doc["Status"]["Power"] | 0) > 0);
    }

    // Energiewerte aus StatusSNS.ENERGY
    JsonObject energy = doc["StatusSNS"]["ENERGY"];
    if (!energy.isNull()) {
      float pwr = energy["Power"] | 0.0f;
      if (devs[i].invertSign) pwr = -pwr;
      devs[i].power1  = pwr;
      devs[i].voltage = energy["Voltage"] | 0.0f;
      devs[i].current = energy["Current"] | 0.0f;
      if (energy.containsKey("Total")) {
        devs[i].energy1 = (energy["Total"] | 0.0f) * 1000.0f; // kWh -> Wh
      }
    }

    devs[i].soc = -1;
    devs[i].online = true;
    devs[i].statusTxt = "OK";
    return;
  }

  // 1. MARSTEK VENUS (MODBUS TCP)
  if (m == "marstek") {
    uint16_t buf[5];
    String errStr = "";
    if (!readMarstekRegisters(devs[i].ip, 32100, 5, buf, errStr)) {
      devs[i].online = false;
      devs[i].statusTxt = errStr;
      return;
    }

    uint32_t rawPwr = (((uint32_t)buf[2] << 16) | buf[3]);
    int32_t pwr = (int32_t)rawPwr;
    if (devs[i].invertSign) pwr = -pwr;

    devs[i].online    = true;
    devs[i].statusTxt = "OK";
    devs[i].power1    = (float)pwr;
    devs[i].soc       = (int)buf[4];
    return;
  }

  // 2A. OPENDTU / OPENDTU-ONBATTERY (GESAMTSUMME ALLER WECHSELRICHTER)
  if (m == "opendtu") {
    String url = "http://" + devs[i].ip + "/api/livedata/status";
    WiFiClient client;
    HTTPClient http;
    http.useHTTP10(true);
    http.setReuse(false);
    http.setConnectTimeout(1000);
    http.setTimeout(1800);
    if (!http.begin(client, url)) {
      devs[i].online = false;
      devs[i].statusTxt = "Offline";
      return;
    }
    http.addHeader("Connection", "close");
    if (devs[i].pass.length() > 0) {
      String u = devs[i].user.length() > 0 ? devs[i].user : "admin";
      http.setAuthorization(u.c_str(), devs[i].pass.c_str());
    }

    int code = http.GET();
    if (code != 200) {
      http.end();
      client.stop();
      devs[i].online = false;
      if (code < 0) devs[i].statusTxt = "Offline (" + String(code) + ")";
      else devs[i].statusTxt = (code == 401) ? "Passwort falsch (401)" : ("HTTP Fehler: " + String(code));
      return;
    }

    StaticJsonDocument<384> filter;
    filter["total"]["Power"]["v"] = true;
    filter["total"]["YieldDay"]["v"] = true;
    filter["total"]["YieldDay"]["u"] = true;
    filter["battery"]["soc"]["v"] = true;

    DynamicJsonDocument doc(1024);
    DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    client.stop();
    server.handleClient();

    if (err) {
      devs[i].online = false;
      devs[i].statusTxt = String("JSON: ") + err.c_str();
      return;
    }

    float pwr = doc["total"]["Power"]["v"] | 0.0f;
    if (devs[i].invertSign) pwr = -pwr;
    devs[i].power1 = pwr;

    if (doc["total"]["YieldDay"].containsKey("v")) {
      float yVal = doc["total"]["YieldDay"]["v"] | 0.0f;
      String yUnit = doc["total"]["YieldDay"]["u"] | "Wh";
      if (yUnit.equalsIgnoreCase("kWh")) yVal *= 1000.0f;
      devs[i].energy1 = yVal;
    }

    if (doc["battery"]["soc"].containsKey("v")) {
      devs[i].soc = (int)round((float)doc["battery"]["soc"]["v"]);
    } else {
      devs[i].soc = -1;
    }

    devs[i].online = true;
    devs[i].statusTxt = "OK";
    return;
  }

  // 2B. OPENDTU EINZEL-WECHSELRICHTER (ÜBER SERIENNUMMER)
  if (m == "opendtu_inv") {
    if (devs[i].invSerial.length() == 0) {
      devs[i].online = false;
      devs[i].statusTxt = "Keine Seriennummer";
      return;
    }

    String url = "http://" + devs[i].ip + "/api/livedata/status?inv=" + devs[i].invSerial;
    WiFiClient client;
    HTTPClient http;
    http.useHTTP10(true);
    http.setReuse(false);
    http.setConnectTimeout(1000);
    http.setTimeout(1800);
    if (!http.begin(client, url)) {
      devs[i].online = false;
      devs[i].statusTxt = "Offline";
      return;
    }
    http.addHeader("Connection", "close");
    if (devs[i].pass.length() > 0) {
      String u = devs[i].user.length() > 0 ? devs[i].user : "admin";
      http.setAuthorization(u.c_str(), devs[i].pass.c_str());
    }

    int code = http.GET();
    if (code != 200) {
      http.end();
      client.stop();
      devs[i].online = false;
      if (code < 0) devs[i].statusTxt = "Offline (" + String(code) + ")";
      else devs[i].statusTxt = (code == 401) ? "Passwort falsch (401)" : ("HTTP Fehler: " + String(code));
      return;
    }

    StaticJsonDocument<1024> filter;
    JsonObject invF = filter["inverters"].createNestedObject();
    invF["serial"] = true;
    invF["reachable"] = true;
    invF["AC"]["0"]["Power"]["v"] = true;
    invF["AC"]["0"]["Voltage"]["v"] = true;
    invF["AC"]["0"]["Current"]["v"] = true;
    invF["AC"]["0"]["YieldDay"]["v"] = true;
    invF["AC"]["0"]["YieldDay"]["u"] = true;
    invF["INV"]["0"]["Temperature"]["v"] = true;
    for (int s = 0; s < 6; s++) {
      invF["DC"][String(s)]["YieldDay"]["v"] = true;
      invF["DC"][String(s)]["YieldDay"]["u"] = true;
    }

    DynamicJsonDocument doc(3072);
    DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    client.stop();
    server.handleClient();

    if (err) {
      devs[i].online = false;
      devs[i].statusTxt = String("JSON: ") + err.c_str();
      return;
    }

    JsonArray invArr = doc["inverters"].as<JsonArray>();
    if (invArr.size() == 0) {
      devs[i].online = false;
      devs[i].statusTxt = "WR nicht gefunden";
      return;
    }

    JsonObject inv = invArr[0];
    for (JsonObject item : invArr) {
      if (item["serial"].as<String>() == devs[i].invSerial) {
        inv = item;
        break;
      }
    }

    if (inv["serial"].as<String>() != devs[i].invSerial) {
      devs[i].online = false;
      devs[i].statusTxt = "WR Seriennr. falsch";
      return;
    }

    bool reachable = inv["reachable"] | false;
    float pwr = inv["AC"]["0"]["Power"]["v"] | 0.0f;
    if (devs[i].invertSign) pwr = -pwr;

    devs[i].power1  = pwr;
    devs[i].voltage = inv["AC"]["0"]["Voltage"]["v"] | 0.0f;
    devs[i].current = inv["AC"]["0"]["Current"]["v"] | 0.0f;

    float dayWh = 0.0f;
    bool hasDayYield = false;
    if (inv["AC"]["0"]["YieldDay"].containsKey("v")) {
      float yVal = inv["AC"]["0"]["YieldDay"]["v"] | 0.0f;
      String yUnit = inv["AC"]["0"]["YieldDay"]["u"] | "Wh";
      if (yUnit.equalsIgnoreCase("kWh")) yVal *= 1000.0f;
      dayWh = yVal;
      hasDayYield = true;
    } else if (inv.containsKey("DC")) {
      JsonObject dcObj = inv["DC"].as<JsonObject>();
      for (JsonPair kv : dcObj) {
        JsonObject chObj = kv.value().as<JsonObject>();
        if (chObj["YieldDay"].containsKey("v")) {
          float yVal = chObj["YieldDay"]["v"] | 0.0f;
          String yUnit = chObj["YieldDay"]["u"] | "Wh";
          if (yUnit.equalsIgnoreCase("kWh")) yVal *= 1000.0f;
          dayWh += yVal;
          hasDayYield = true;
        }
      }
    }
    if (hasDayYield) {
      devs[i].energy1 = dayWh;
    }

    if (inv["INV"]["0"]["Temperature"].containsKey("v")) {
      devs[i].temp = inv["INV"]["0"]["Temperature"]["v"] | -99.0f;
    } else {
      devs[i].temp = -99.0f;
    }

    devs[i].soc = -1;
    devs[i].online = reachable;
    devs[i].statusTxt = reachable ? "OK" : "WR offline (Nacht)";
    return;
  }

  // 3A. SHELLY PRO 3EM (KOMPAKTE EINZEL-ENDPUNKTE UM JSON-OVERFLOW ZU VERMEIDEN)
  if (m == "pro3em") {
    String payloadEm = "";
    int codeEm = shellyHttpGet(devs[i].ip, "/rpc/EM.GetStatus?id=0", true, devs[i].user, devs[i].pass, payloadEm);
    if (codeEm != 200) {
      devs[i].online = false;
      if (codeEm < 0) devs[i].statusTxt = "Offline (" + String(codeEm) + ")";
      else devs[i].statusTxt = (codeEm == 401) ? "Passwort falsch (401)" : ("HTTP Fehler: " + String(codeEm));
      return;
    }

    DynamicJsonDocument docEm(2048);
    DeserializationError errEm = deserializeJson(docEm, payloadEm);
    if (errEm) {
      devs[i].online = false;
      devs[i].statusTxt = String("JSON EM: ") + errEm.c_str();
      return;
    }

    devs[i].l1      = docEm["a_act_power"] | 0.0f;
    devs[i].l2      = docEm["b_act_power"] | 0.0f;
    devs[i].l3      = docEm["c_act_power"] | 0.0f;
    devs[i].power1  = docEm["total_act_power"] | 0.0f;
    devs[i].voltage = docEm["a_voltage"] | 0.0f;
    devs[i].current = docEm["total_current"] | 0.0f;

    delay(15);
    String payloadData = "";
    int codeData = shellyHttpGet(devs[i].ip, "/rpc/EMData.GetStatus?id=0", true, devs[i].user, devs[i].pass, payloadData);
    if (codeData == 200) {
      DynamicJsonDocument docData(1536);
      if (!deserializeJson(docData, payloadData) && docData.containsKey("total_act")) {
        devs[i].energy1 = docData["total_act"].as<float>();
      }
    }

    if (devs[i].invertSign) {
      devs[i].power1 = -devs[i].power1;
      devs[i].l1     = -devs[i].l1;
      devs[i].l2     = -devs[i].l2;
      devs[i].l3     = -devs[i].l3;
    }

    devs[i].online = true;
    devs[i].statusTxt = "OK";
    devs[i].soc = -1;
    return;
  }

  // 3B. ÜBRIGE SHELLY GERÄTE (GEN1 & GEN2/PLUS/PRO/GEN3)
  bool isGen2 = (m == "gen2_1ch" || m == "gen2_2ch" || m == "gen2_3ch" || m == "gen2_4ch");
  String uri = isGen2 ? "/rpc/Shelly.GetStatus" : "/status";
  String payload = "";

  int code = shellyHttpGet(devs[i].ip, uri, isGen2, devs[i].user, devs[i].pass, payload);

  if (code != 200) {
    devs[i].online = false;
    if (code < 0) devs[i].statusTxt = "Offline (" + String(code) + ")";
    else devs[i].statusTxt = (code == 401) ? "Passwort falsch (401)" : ("HTTP Fehler: " + String(code));
    return;
  }

  DynamicJsonDocument doc(8192);
  DeserializationError err;

  if (isGen2) {
    StaticJsonDocument<768> filter;
    for (int c = 0; c < 4; c++) {
      String swKey = "switch:" + String(c);
      filter[swKey]["output"] = true;
      filter[swKey]["apower"] = true;
      filter[swKey]["voltage"] = true;
      filter[swKey]["current"] = true;
      filter[swKey]["aenergy"]["total"] = true;
      filter[swKey]["temperature"]["tC"] = true;
    }
    filter["sys"]["temperature"] = true;

    err = deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  } else {
    err = deserializeJson(doc, payload);
  }

  if (err) {
    devs[i].online = false;
    devs[i].statusTxt = String("JSON: ") + err.c_str();
    return;
  }

  devs[i].online = true;
  devs[i].statusTxt = "OK";
  devs[i].soc = -1;

  if (m == "gen2_1ch") {
    JsonObject sw0 = doc["switch:0"];
    if (!sw0.isNull()) {
      devs[i].state1  = sw0["output"] | false;
      devs[i].power1  = sw0["apower"] | 0.0f;
      devs[i].voltage = sw0["voltage"] | 0.0f;
      devs[i].current = sw0["current"] | 0.0f;
      if (sw0["aenergy"].containsKey("total")) devs[i].energy1 = sw0["aenergy"]["total"].as<float>();
      if (sw0["temperature"].containsKey("tC")) devs[i].temp = sw0["temperature"]["tC"].as<float>();
    }
  }
  else if (m == "gen2_2ch") {
    JsonObject sw0 = doc["switch:0"];
    if (!sw0.isNull()) {
      devs[i].state1  = sw0["output"] | false;
      devs[i].power1  = sw0["apower"] | 0.0f;
      devs[i].voltage = sw0["voltage"] | 0.0f;
      devs[i].current = sw0["current"] | 0.0f;
      if (sw0["aenergy"].containsKey("total")) devs[i].energy1 = sw0["aenergy"]["total"].as<float>();
      if (sw0["temperature"].containsKey("tC")) devs[i].temp = sw0["temperature"]["tC"].as<float>();
    }
    JsonObject sw1 = doc["switch:1"];
    if (!sw1.isNull()) {
      devs[i].state2 = sw1["output"] | false;
      devs[i].power2 = sw1["apower"] | 0.0f;
      if (sw1["aenergy"].containsKey("total")) devs[i].energy2 = sw1["aenergy"]["total"].as<float>();
    }
  }
  else if (m == "gen2_3ch") {
    JsonObject sw0 = doc["switch:0"];
    if (!sw0.isNull()) {
      devs[i].state1 = sw0["output"] | false;
      if (sw0["temperature"].containsKey("tC")) devs[i].temp = sw0["temperature"]["tC"].as<float>();
    }
    JsonObject sw1 = doc["switch:1"];
    if (!sw1.isNull()) devs[i].state2 = sw1["output"] | false;
    JsonObject sw2 = doc["switch:2"];
    if (!sw2.isNull()) devs[i].state3 = sw2["output"] | false;

    if (doc["sys"].containsKey("temperature")) {
      devs[i].temp = doc["sys"]["temperature"].as<float>();
    }
  }
  else if (m == "gen2_4ch") {
    JsonObject sw0 = doc["switch:0"];
    if (!sw0.isNull()) {
      devs[i].state1  = sw0["output"] | false;
      devs[i].power1  = sw0["apower"] | 0.0f;
      devs[i].voltage = sw0["voltage"] | 0.0f;
      devs[i].current = sw0["current"] | 0.0f;
      if (sw0["aenergy"].containsKey("total")) devs[i].energy1 = sw0["aenergy"]["total"].as<float>();
      if (sw0["temperature"].containsKey("tC")) devs[i].temp = sw0["temperature"]["tC"].as<float>();
    }
    JsonObject sw1 = doc["switch:1"];
    if (!sw1.isNull()) {
      devs[i].state2 = sw1["output"] | false;
      devs[i].power2 = sw1["apower"] | 0.0f;
      if (sw1["aenergy"].containsKey("total")) devs[i].energy2 = sw1["aenergy"]["total"].as<float>();
    }
    JsonObject sw2 = doc["switch:2"];
    if (!sw2.isNull()) {
      devs[i].state3 = sw2["output"] | false;
      devs[i].power3 = sw2["apower"] | 0.0f;
      if (sw2["aenergy"].containsKey("total")) devs[i].energy3 = sw2["aenergy"]["total"].as<float>();
    }
    JsonObject sw3 = doc["switch:3"];
    if (!sw3.isNull()) {
      devs[i].state4 = sw3["output"] | false;
      devs[i].power4 = sw3["apower"] | 0.0f;
      if (sw3["aenergy"].containsKey("total")) devs[i].energy4 = sw3["aenergy"]["total"].as<float>();
    }
  }
  else if (m == "gen1_1ch") {
    if (doc.containsKey("relays")) {
      devs[i].state1 = doc["relays"][0]["ison"] | false;
    }
    if (doc.containsKey("meters")) {
      devs[i].power1  = doc["meters"][0]["power"] | 0.0f;
      float wm = doc["meters"][0]["total"] | 0.0f;
      devs[i].energy1 = wm / 60.0f;
    }
    if (doc.containsKey("temperature")) {
      devs[i].temp = doc["temperature"].as<float>();
    }
  }
  else if (m == "gen1_2ch") {
    if (doc.containsKey("relays")) {
      devs[i].state1 = doc["relays"][0]["ison"] | false;
      devs[i].state2 = doc["relays"][1]["ison"] | false;
    }
    if (doc.containsKey("meters")) {
      devs[i].power1  = doc["meters"][0]["power"] | 0.0f;
      devs[i].energy1 = (doc["meters"][0]["total"] | 0.0f) / 60.0f;
      devs[i].power2  = doc["meters"][1]["power"] | 0.0f;
      devs[i].energy2 = (doc["meters"][1]["total"] | 0.0f) / 60.0f;
    }
    if (doc.containsKey("temperature")) {
      devs[i].temp = doc["temperature"].as<float>();
    }
  }
  else if (m == "3em_gen1") {
    if (doc.containsKey("emeters")) {
      devs[i].l1      = doc["emeters"][0]["power"] | 0.0f;
      devs[i].l2      = doc["emeters"][1]["power"] | 0.0f;
      devs[i].l3      = doc["emeters"][2]["power"] | 0.0f;
      devs[i].power1  = devs[i].l1 + devs[i].l2 + devs[i].l3;
      devs[i].voltage = doc["emeters"][0]["voltage"] | 0.0f;
      devs[i].current = (doc["emeters"][0]["current"] | 0.0f) + (doc["emeters"][1]["current"] | 0.0f) + (doc["emeters"][2]["current"] | 0.0f);
      float totWh = ((doc["emeters"][0]["total"] | 0.0f) +
                     (doc["emeters"][1]["total"] | 0.0f) +
                     (doc["emeters"][2]["total"] | 0.0f)) / 60.0f;
      devs[i].energy1 = totWh;
    }
  }

  if (devs[i].invertSign) {
    devs[i].power1 = -devs[i].power1;
    devs[i].power2 = -devs[i].power2;
    devs[i].power3 = -devs[i].power3;
    devs[i].power4 = -devs[i].power4;
    devs[i].l1     = -devs[i].l1;
    devs[i].l2     = -devs[i].l2;
    devs[i].l3     = -devs[i].l3;
  }
}
