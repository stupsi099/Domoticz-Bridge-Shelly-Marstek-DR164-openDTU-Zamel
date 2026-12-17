#pragma once
// Marstek Venus Modbus TCP communication and CT-mode reset.
// Requires WiFiClient, WebServer, devs[], MAX_DEVICES and server from the main sketch.

// ==================== MARSTEK MODBUS TCP HELFER (DAUERHAFTE VERBINDUNG) ====================
WiFiClient marstekClient;
String     marstekLastIp  = "";
uint16_t   marstekTransId = 1;

bool readMarstekRegisters(const String& ip, uint16_t startReg, uint16_t numRegs, uint16_t* destBuffer, String& errOut) {
  if (marstekLastIp != ip) {
    marstekClient.stop();
    marstekLastIp = ip;
  }

  if (!marstekClient.connected()) {
    marstekClient.stop();
    marstekClient.setTimeout(1000);
    if (!marstekClient.connect(ip.c_str(), 502, 1000)) {
      errOut = "Marstek TCP-Fehler";
      return false;
    }
    marstekClient.setNoDelay(true);
  }

  while (marstekClient.available()) {
    marstekClient.read();
  }

  marstekTransId++;
  uint8_t req[12] = {
    (uint8_t)(marstekTransId >> 8), (uint8_t)(marstekTransId & 0xFF),
    0x00, 0x00, 0x00, 0x06,
    1, 0x03,
    (uint8_t)(startReg >> 8), (uint8_t)(startReg & 0xFF),
    (uint8_t)(numRegs >> 8), (uint8_t)(numRegs & 0xFF)
  };

  if (marstekClient.write(req, 12) != 12) {
    marstekClient.stop();
    errOut = "Marstek Sende-Fehler";
    return false;
  }

  int expectedBytes = 9 + (numRegs * 2);
  unsigned long startWait = millis();
  while (marstekClient.available() < expectedBytes && (millis() - startWait) < 1200) {
    server.handleClient();
    delay(5);
  }

  if (marstekClient.available() < 9) {
    marstekClient.stop();
    errOut = "Marstek Timeout";
    return false;
  }

  uint8_t resp[64];
  int len = marstekClient.read(resp, sizeof(resp));

  if (len >= 9 && (resp[7] & 0x80)) {
    errOut = "Modbus-Fehler 0x" + String(resp[8], HEX);
    marstekClient.stop();
    return false;
  }

  if (len < expectedBytes || resp[0] != (uint8_t)(marstekTransId >> 8) ||
      resp[1] != (uint8_t)(marstekTransId & 0xFF) || resp[2] != 0 || resp[3] != 0 ||
      resp[6] != 1 || resp[7] != 0x03 || resp[8] != (numRegs * 2) ||
      resp[4] != 0 || resp[5] != (uint8_t)(3 + numRegs * 2)) {
    marstekClient.stop();
    errOut = "Antwort ungueltig";
    return false;
  }

  for (uint16_t i = 0; i < numRegs; i++) {
    destBuffer[i] = ((uint16_t)resp[9 + i * 2] << 8) | resp[10 + i * 2];
  }
  return true;
}

// Einzelnes Holding-Register über Modbus TCP schreiben (Funktionscode 0x06)
bool writeMarstekRegister(const String& ip, uint16_t regAddr, uint16_t value, String& errOut) {
  if (marstekLastIp != ip) {
    marstekClient.stop();
    marstekLastIp = ip;
  }

  if (!marstekClient.connected()) {
    marstekClient.stop();
    marstekClient.setTimeout(1200);
    if (!marstekClient.connect(ip.c_str(), 502, 1200)) {
      errOut = "Marstek TCP-Verbindung fehlgeschlagen";
      return false;
    }
    marstekClient.setNoDelay(true);
  }

  while (marstekClient.available()) {
    marstekClient.read();
  }

  marstekTransId++;
  uint8_t req[12] = {
    (uint8_t)(marstekTransId >> 8), (uint8_t)(marstekTransId & 0xFF),
    0x00, 0x00, 0x00, 0x06,
    1, 0x06,
    (uint8_t)(regAddr >> 8), (uint8_t)(regAddr & 0xFF),
    (uint8_t)(value >> 8), (uint8_t)(value & 0xFF)
  };

  if (marstekClient.write(req, 12) != 12) {
    marstekClient.stop();
    errOut = "Modbus Sende-Fehler";
    return false;
  }

  unsigned long startWait = millis();
  while (marstekClient.available() < 12 && (millis() - startWait) < 1500) {
    server.handleClient();
    delay(5);
  }

  if (marstekClient.available() < 9) {
    marstekClient.stop();
    errOut = "Modbus Schreib-Timeout";
    return false;
  }

  uint8_t resp[32];
  int len = marstekClient.read(resp, sizeof(resp));
  if (len >= 9 && (resp[7] & 0x80)) {
    errOut = "Modbus Fehlercode 0x" + String(resp[8], HEX);
    marstekClient.stop();
    return false;
  }
  if (len != 12 || resp[0] != (uint8_t)(marstekTransId >> 8) ||
      resp[1] != (uint8_t)(marstekTransId & 0xFF) || resp[2] != 0 || resp[3] != 0 ||
      resp[4] != 0 || resp[5] != 6 || resp[6] != 1 || resp[7] != 0x06 ||
      resp[8] != (uint8_t)(regAddr >> 8) || resp[9] != (uint8_t)regAddr ||
      resp[10] != (uint8_t)(value >> 8) || resp[11] != (uint8_t)value) {
    marstekClient.stop();
    errOut = "Modbus-Schreibantwort ungueltig";
    return false;
  }

  return true;
}

// CT-/Automatik-Modus des Marstek Venus per Modbus neu starten (Smartmeter-Reconnect)
bool resetMarstekCtMode(int i, String& msgOut) {
  if (i < 0 || i >= MAX_DEVICES || devs[i].ip.length() < 7) {
    msgOut = "Keine gültige IP im Slot eingetragen!";
    return false;
  }

  String ip = devs[i].ip;
  String err = "";

  if (!devs[i].active || devs[i].model != "marstek") {
    msgOut = "Slot ist kein aktiver Marstek Venus!";
    return false;
  }

  // 1. RS-485 Fremdsteuerung deaktivieren (42000 = 21947 / 0x55BB)
  if (!writeMarstekRegister(ip, 42000, 21947, err)) {
    msgOut = "Fehler Register 42000 (21947): " + err;
    return false;
  }
  delay(150);

  // 2. User Work Mode auf Manuell/Stop setzen (43000 = 0)
  if (!writeMarstekRegister(ip, 43000, 0, err)) {
    msgOut = "Fehler Register 43000 (0): " + err;
    return false;
  }

  // Kurze Pause zur Neuinitialisierung
  unsigned long t0 = millis();
  while (millis() - t0 < 600) {
    server.handleClient();
    delay(10);
  }

  // 3. User Work Mode zurück auf Auto / CT-Modus setzen (43000 = 1)
  if (!writeMarstekRegister(ip, 43000, 1, err)) {
    msgOut = "Fehler Register 43000 (1): " + err;
    return false;
  }

  msgOut = "CT-Modus erfolgreich neu gestartet (Reg 43000: 0 -> 1)!";
  return true;
}
