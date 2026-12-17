#pragma once
// Domoticz HTTP/MQTT output.
// Requires network clients, devs[], domoticz settings and server from the main sketch.

// ==================== DOMOTICZ HTTP / MQTT ====================
String lastDomoStatus = "Warte auf Senden...";
bool domoMqttBufferReady = false;
int domoSwitchIdx[MAX_DEVICES][4] = {};
bool domoSwitchState[MAX_DEVICES][4] = {};
bool domoSwitchStateKnown[MAX_DEVICES][4] = {};

void invalidateDomoSwitchCache(int deviceSlot) {
  if (deviceSlot < 0 || deviceSlot >= MAX_DEVICES) return;
  for (int channel = 0; channel < 4; channel++) {
    domoSwitchStateKnown[deviceSlot][channel] = false;
  }
}

void invalidateAllDomoSwitchCaches() {
  for (int i = 0; i < MAX_DEVICES; i++) invalidateDomoSwitchCache(i);
}

void recordDomoSwitchState(int deviceSlot, int channel, int idx, bool isOn) {
  if (deviceSlot < 0 || deviceSlot >= MAX_DEVICES || channel < 0 || channel >= 4 || idx <= 0) return;
  domoSwitchIdx[deviceSlot][channel] = idx;
  domoSwitchState[deviceSlot][channel] = isOn;
  domoSwitchStateKnown[deviceSlot][channel] = true;
}

void handleDomoticzMqttMessage(char* topic, byte* payload, unsigned int length);

void configureDomoticzMqtt() {
  if (domoMqttClient.connected()) domoMqttClient.disconnect();
  domoMqttClient.setServer(domoMqttIp.c_str(), domoMqttPort);
  domoMqttClient.setSocketTimeout(2);
  domoMqttClient.setCallback(handleDomoticzMqttMessage);
  domoMqttBufferReady = domoMqttClient.setBufferSize(512);
  if (!domoMqttBufferReady) {
    lastDomoStatus = "Fehler MQTT-Puffer";
    Serial.println("[Domoticz MQTT] Empfangspuffer konnte nicht vergroessert werden.");
  }
  nextDomoMqttConnectAttempt = 0;
}

void handleDomoticzMqttMessage(char* topic, byte* payload, unsigned int length) {
  if (!topic || strcmp(topic, "domoticz/out") != 0) return;

  StaticJsonDocument<512> doc;
  DeserializationError error = deserializeJson(doc, payload, length);
  if (error || !doc["idx"].is<int>() || !doc["nvalue"].is<int>()) {
    lastDomoStatus = "Fehler MQTT-Rückkanal: ungültige Nachricht";
    return;
  }

  int idx = doc["idx"].as<int>();
  int nvalue = doc["nvalue"].as<int>();
  if (idx <= 0 || (nvalue != 0 && nvalue != 1)) return;

  for (int i = 0; i < MAX_DEVICES; i++) {
    if (!devs[i].active || devs[i].domoTransport != "mqtt") continue;

    int channel = -1;
    if (idx == devs[i].idxSw1) channel = 0;
    else if (idx == devs[i].idxSw2) channel = 1;
    else if (idx == devs[i].idxSw3) channel = 2;
    else if (idx == devs[i].idxSw4) channel = 3;
    if (channel < 0) continue;

    bool turnOn = (nvalue == 1);
    if (switchShellyDevice(i, channel, turnOn)) {
      if (channel == 0) devs[i].state1 = turnOn;
      else if (channel == 1) devs[i].state2 = turnOn;
      else if (channel == 2) devs[i].state3 = turnOn;
      else devs[i].state4 = turnOn;
      recordDomoSwitchState(i, channel, idx, turnOn);
      nextPollDue[i] = millis() + max((uint32_t)3000, pollInterval);
      lastDomoStatus = "OK MQTT Schalten (IDX " + String(idx) + ")";
      Serial.printf("[Domoticz MQTT] IDX %d -> Slot %d Kanal %d: %s\n",
                    idx, i + 1, channel + 1, turnOn ? "On" : "Off");
    } else {
      lastDomoStatus = "Fehler MQTT Schalten (IDX " + String(idx) + ")";
      Serial.printf("[Domoticz MQTT] Schalten fehlgeschlagen: IDX %d, Slot %d Kanal %d\n",
                    idx, i + 1, channel + 1);
    }
    return;
  }
}

bool ensureDomoticzMqttConnected() {
  if (!domoMqttBufferReady) {
    lastDomoStatus = "Fehler MQTT-Puffer";
    return false;
  }
  if (domoMqttIp.length() == 0) {
    lastDomoStatus = "Fehler MQTT: Broker-Adresse fehlt";
    return false;
  }
  if (domoMqttClient.connected()) return true;
  if ((int32_t)(millis() - nextDomoMqttConnectAttempt) < 0) return false;
  nextDomoMqttConnectAttempt = millis() + 5000;

  String clientId = "ShellyBridge-" + WiFi.macAddress();
  clientId.replace(":", "");
  bool connected = domoMqttUser.length() > 0
      ? domoMqttClient.connect(clientId.c_str(), domoMqttUser.c_str(), domoMqttPass.c_str())
      : domoMqttClient.connect(clientId.c_str());
  if (!connected) {
    lastDomoStatus = "Fehler MQTT Verbindung (" + String(domoMqttClient.state()) + ")";
    return false;
  }
  if (!domoMqttClient.subscribe("domoticz/out")) {
    domoMqttClient.disconnect();
    lastDomoStatus = "Fehler MQTT Topic-Abonnement";
    return false;
  }
  lastDomoStatus = "MQTT verbunden";
  return true;
}

void maintainDomoticzMqtt() {
  bool needed = false;
  for (int i = 0; i < MAX_DEVICES; i++) {
    if (devs[i].active && devs[i].domoTransport == "mqtt") {
      needed = true;
      break;
    }
  }

  if (!needed) {
    if (domoMqttClient.connected()) domoMqttClient.disconnect();
    return;
  }

  if (ensureDomoticzMqttConnected()) domoMqttClient.loop();
}

void sendDomoMqttUpdate(int idx, int nvalue, const String& svalue, const String& label) {
  if (!ensureDomoticzMqttConnected()) return;

  StaticJsonDocument<192> doc;
  doc["idx"] = idx;
  doc["nvalue"] = nvalue;
  doc["svalue"] = svalue;
  String payload;
  serializeJson(doc, payload);
  if (domoMqttClient.publish("domoticz/in", payload.c_str())) {
    lastDomoStatus = "OK MQTT (" + label + ")";
  } else {
    lastDomoStatus = "Fehler MQTT Senden (" + label + ")";
  }
}

bool sendDomoMqttSwitchUpdate(int idx, bool isOn, const String& label) {
  if (!ensureDomoticzMqttConnected()) return false;

  StaticJsonDocument<192> doc;
  doc["command"] = "switchlight";
  doc["idx"] = idx;
  doc["switchcmd"] = isOn ? "On" : "Off";
  String payload;
  serializeJson(doc, payload);
  if (domoMqttClient.publish("domoticz/in", payload.c_str())) {
    lastDomoStatus = "OK MQTT (" + label + ")";
    return true;
  } else {
    lastDomoStatus = "Fehler MQTT Senden (" + label + ")";
    return false;
  }
}

bool sendDomoRequest(const String& url, const String& label) {
  if (domoIp.length() < 7) return false;

  WiFiClient client;
  HTTPClient http;
  http.useHTTP10(true);
  http.setReuse(false);
  http.setConnectTimeout(1000);
  http.setTimeout(1800);

  if (!http.begin(client, url)) {
    lastDomoStatus = "Fehler Begin (" + label + ")";
    return false;
  }
  http.addHeader("Connection", "close");

  if (domoUser.length() > 0) {
    http.setAuthorization(domoUser.c_str(), domoPass.c_str());
  }

  int code = http.GET();
  bool success = false;
  if (code == 200) {
    String resp = http.getString();
    if (resp.indexOf("\"OK\"") != -1 || resp.indexOf("\"status\" : \"OK\"") != -1) {
      lastDomoStatus = "OK (" + label + ")";
      success = true;
    } else {
      lastDomoStatus = "Domoticz Ablehnung (" + label + ")";
    }
  } else {
    lastDomoStatus = "Fehler HTTP " + String(code) + " (" + label + ")";
  }

  http.end();
  client.stop();
  server.handleClient();
  delay(25);
  return success;
}

void sendDomoUdevice(int deviceSlot, int idx, int nvalue, const String& svalue) {
  if (idx <= 0) return;
  String label = "IDX " + String(idx);
  if (devs[deviceSlot].domoTransport == "mqtt") {
    sendDomoMqttUpdate(idx, nvalue, svalue, label);
    return;
  }
  String url = "http://" + domoIp + ":" + String(domoPort) +
               "/json.htm?type=command&param=udevice&idx=" + String(idx) +
               "&nvalue=" + String(nvalue) + "&svalue=" + svalue;
  sendDomoRequest(url, label);
}

void sendDomoSwitch(int deviceSlot, int channel, int idx, bool isOn) {
  if (idx <= 0 || deviceSlot < 0 || deviceSlot >= MAX_DEVICES ||
      channel < 0 || channel >= 4) return;
  if (domoSwitchStateKnown[deviceSlot][channel] &&
      domoSwitchIdx[deviceSlot][channel] == idx &&
      domoSwitchState[deviceSlot][channel] == isOn) return;

  int nval = isOn ? 1 : 0;
  String label = "Switch IDX " + String(idx);
  bool success;
  if (devs[deviceSlot].domoTransport == "mqtt") {
    success = sendDomoMqttSwitchUpdate(idx, isOn, label);
  } else {
    String url = "http://" + domoIp + ":" + String(domoPort) +
                 "/json.htm?type=command&param=udevice&idx=" + String(idx) +
                 "&nvalue=" + String(nval) + "&svalue=";
    success = sendDomoRequest(url, label);
  }

  if (success) {
    recordDomoSwitchState(deviceSlot, channel, idx, isOn);
  }
}

void sendDeviceSwitchesToDomoticz(int i) {
  if (i < 0 || i >= MAX_DEVICES || !devs[i].active || !devs[i].online) return;

  if (devs[i].idxSw1 > 0)  sendDomoSwitch(i, 0, devs[i].idxSw1, devs[i].state1);
  if (devs[i].idxSw2 > 0)  sendDomoSwitch(i, 1, devs[i].idxSw2, devs[i].state2);
  if (devs[i].idxSw3 > 0)  sendDomoSwitch(i, 2, devs[i].idxSw3, devs[i].state3);
  if (devs[i].idxSw4 > 0)  sendDomoSwitch(i, 3, devs[i].idxSw4, devs[i].state4);
}

void sendDeviceSensorsToDomoticz(int i) {
  if (i < 0 || i >= MAX_DEVICES || !devs[i].active || !devs[i].online) return;

  if (devs[i].idxPwr1 > 0) sendDomoUdevice(i, devs[i].idxPwr1, 0, String(devs[i].power1, 1));
  if (devs[i].idxCnt1 > 0) sendDomoUdevice(i, devs[i].idxCnt1, 0, String(devs[i].power1, 1) + ";" + String(devs[i].energy1, 1));
  if (devs[i].idxPwr2 > 0) sendDomoUdevice(i, devs[i].idxPwr2, 0, String(devs[i].power2, 1));
  if (devs[i].idxCnt2 > 0) sendDomoUdevice(i, devs[i].idxCnt2, 0, String(devs[i].power2, 1) + ";" + String(devs[i].energy2, 1));
  if (devs[i].idxPwr3 > 0) sendDomoUdevice(i, devs[i].idxPwr3, 0, String(devs[i].power3, 1));
  if (devs[i].idxCnt3 > 0) sendDomoUdevice(i, devs[i].idxCnt3, 0, String(devs[i].power3, 1) + ";" + String(devs[i].energy3, 1));
  if (devs[i].idxPwr4 > 0) sendDomoUdevice(i, devs[i].idxPwr4, 0, String(devs[i].power4, 1));
  if (devs[i].idxCnt4 > 0) sendDomoUdevice(i, devs[i].idxCnt4, 0, String(devs[i].power4, 1) + ";" + String(devs[i].energy4, 1));

  if (devs[i].idxL1 > 0)   sendDomoUdevice(i, devs[i].idxL1, 0, String(devs[i].l1, 1));
  if (devs[i].idxL2 > 0)   sendDomoUdevice(i, devs[i].idxL2, 0, String(devs[i].l2, 1));
  if (devs[i].idxL3 > 0)   sendDomoUdevice(i, devs[i].idxL3, 0, String(devs[i].l3, 1));
  if (devs[i].idxVolt > 0) sendDomoUdevice(i, devs[i].idxVolt, 0, String(devs[i].voltage, 1));
  if (devs[i].idxCurr > 0) sendDomoUdevice(i, devs[i].idxCurr, 0, String(devs[i].current, 2));
  if (devs[i].idxTemp > 0 && devs[i].temp > -90) sendDomoUdevice(i, devs[i].idxTemp, 0, String(devs[i].temp, 1));
  if (devs[i].idxSoc > 0 && devs[i].soc >= 0)    sendDomoUdevice(i, devs[i].idxSoc, 0, String(devs[i].soc));
}

void sendDeviceToDomoticz(int i) {
  sendDeviceSwitchesToDomoticz(i);
  sendDeviceSensorsToDomoticz(i);
}
