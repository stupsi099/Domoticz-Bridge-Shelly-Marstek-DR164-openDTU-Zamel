#pragma once
// Zamel MEW-01 MQTT payload processing.
// Requires the global devs[] device table and MAX_DEVICES from the main sketch.

// ==================== ZAMEL MEW-01 MQTT VERARBEITUNG ====================
void handleZamelMqttMessage(const String& topic, const String& payload) {
  String trimmedPayload = payload;
  trimmedPayload.trim();
  if (trimmedPayload.length() == 0) return;

  char* endPtr = nullptr;
  float val = strtof(trimmedPayload.c_str(), &endPtr);
  if (endPtr == trimmedPayload.c_str() || *endPtr != '\0' ||
      !isfinite(val)) {
    return;
  }

  for (int i = 0; i < MAX_DEVICES; i++) {
    if (!devs[i].active || devs[i].model != "zamel_mew01") continue;

    // Wenn ein Topic-Prefix / ID eingetragen ist, muss das Topic damit beginnen.
    // Wenn das Feld leer ist, werden ALLE eingehenden MEW-01 Topics akzeptiert!
    if (devs[i].mqttTopic.length() > 0 && !topic.startsWith(devs[i].mqttTopic)) {
      continue;
    }

    bool matched = false;
    float sign = devs[i].invertSign ? -1.0f : 1.0f;

    if (topic.endsWith("/phases/1/power_active")) {
      devs[i].l1 = val * sign;
      matched = true;
    } else if (topic.endsWith("/phases/2/power_active")) {
      devs[i].l2 = val * sign;
      matched = true;
    } else if (topic.endsWith("/phases/3/power_active")) {
      devs[i].l3 = val * sign;
      matched = true;
    } else if (topic.endsWith("/phases/1/voltage")) {
      devs[i].voltage = val;
      matched = true;
    } else if (topic.endsWith("/phases/1/current") || topic.endsWith("/phases/2/current") || topic.endsWith("/phases/3/current")) {
      // Optionaler Stromwert
      matched = true;
    } else if (topic.endsWith("/total_forward_active_energy")) {
      devs[i].energy1 = val * 1000.0f; // kWh -> Wh
      matched = true;
    }

    if (matched) {
      devs[i].power1 = devs[i].l1 + devs[i].l2 + devs[i].l3;
      devs[i].online = true;
      devs[i].statusTxt = "OK (MQTT)";
      devs[i].lastMqttMsg = millis();
    }
  }
}
