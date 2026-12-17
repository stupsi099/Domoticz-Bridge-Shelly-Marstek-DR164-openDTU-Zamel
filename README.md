# Shelly / Domoticz Bridge – überarbeitete Projektstruktur

## Dateien

Alle Dateien müssen gemeinsam im Arduino-Sketchordner `Shelly_Domoticz_Bridge` liegen:

- `Shelly_Domoticz_Bridge.ino` – Hauptprogramm, Gerätekonfiguration, Webserver, LittleFS, WLAN, MQTT-Broker und Scheduler
- `shelly_api.h` – Shelly Gen1/Gen2/Gen3 sowie OpenBeken HTTP-Kommunikation, Abfrage und Schaltbefehle
- `modbus_marstek.h` – Marstek Venus Modbus TCP und CT-Modus-Reset
- `mqtt_handler.h` – Zamel MEW-01 MQTT-Nachrichtenverarbeitung
- `domoticz_api.h` – Domoticz HTTP/JSON- und MQTT-Übertragung
- `webpages.h` – Weboberfläche und Konfigurationsseite

## Installation

### Arduino IDE

1. Entpacke das ZIP in einen Ordner namens `Shelly_Domoticz_Bridge`.
2. Öffne `Shelly_Domoticz_Bridge.ino` in der Arduino IDE.
3. Installiere die für das Projekt benötigten ESP32-, ArduinoJson-, PicoMQTT- und PubSubClient-Bibliotheken.
4. Wähle dein ESP32-Board und kompiliere.
5. Vor dem Flashen: sichere deine bestehende Konfiguration bzw. exportiere ein Backup aus der Bridge.

### PlatformIO

Das Projekt enthält eine fertige `platformio.ini` für einen ESP32 Dev Module:

1. Öffne den Projektordner in Visual Studio Code mit der PlatformIO-Erweiterung.
2. PlatformIO lädt beim ersten Build ESP32-Core, ArduinoJson und PicoMQTT automatisch.
3. Baue das Projekt mit `PlatformIO: Build`.
4. Verbinde den ESP32 und starte `PlatformIO: Upload`.
5. Der serielle Monitor läuft mit 115200 Baud.

Alternativ in einem Terminal:

```powershell
pio run
pio run --target upload
pio device monitor
```

## Kompatibilität
- ESP32 mit 4mb.
- Domoticz kommunikation über MQTT oder HTTP.
- Nur die wichtigesten Daten von den einzelnen Geräten werden abgefragt. und in der WEB-Oberfläche angezeigt.
- Nur Geräte die eine IDX zugewiesen bekommen, werden zum Domoticz übertragen !!
- Im Domoticz müssen DUMMI Devices angelegt werden.
- Enthaltene Gerätetypen: Shelly Gen1 1-/2-Kanal, Shelly Gen2/Pro 1-/2-/3-/4-Kanal, Shelly Pro 3EM, Shelly 3EM Gen1, OpenBeken, OpenDTU (Summe und Einzelwechselrichter), Marstek Venus und Zamel MEW-01 via MQTT.
- 16 Slots frei wählbar.

## Hinweise

- Der LittleFS-Mount formatiert bei einem Mount-Fehler nicht automatisch. Das schützt vorhandene Daten vor unbeabsichtigtem Löschen.
- Das Poll- und Domoticz-Intervall wird je aktivem Gerät interpretiert.
- Die Domoticz-Übertragungsart (HTTP oder MQTT) wird pro Gerät im jeweiligen Slot gewählt; Standard ist HTTP. Die Auswahl gilt für beide Richtungen: HTTP-Geräte nutzen HTTP-Updates und Action-URLs; MQTT-Geräte senden an `domoticz/in` und empfangen Schaltbefehle auf `domoticz/out`. MQTT-Schalter werden mit `switchlight` aktualisiert, Messwerte mit `udevice`. Messwerte werden im eingestellten Domoticz-Intervall gesendet; Schalterzustände nur beim ersten erfolgreichen Sync und bei Zustandsänderungen. MQTT-Broker-Adresse, Port und optionale Zugangsdaten werden zentral unter „Domoticz Einstellungen“ eingetragen. Domoticz muss mit diesem Broker verbunden sein und MQTT-Eingaben aktivieren.
- Die Bridge verwendet für MQTT derzeit eine unverschlüsselte TCP-Verbindung (typischerweise Port 1883). Benutzername und Passwort verschlüsseln den MQTT-Verkehr nicht; für vertrauliche Netze verwenden oder den Broker entsprechend absichern.
- Das Webinterface besitzt in dieser Version weiterhin keine eigene Authentifizierung. Nicht direkt aus dem Internet erreichbar machen.
- Ein vollständiger Hardware- und Toolchain-Build ist in dieser Umgebung nicht möglich gewesen; vor dem Produktiveinsatz bitte mit der verwendeten ESP32-Core-Version kompilieren und alle Gerätetypen praktisch testen.


## Administrationsschutz der Konfigurationsseite

- Aufruf von `/config` mit HTTP-Basic-Authentifizierung geschützt.
- Benutzername fest: `admin`; Standardpasswort: `password`.
- Das Passwort kann im Abschnitt „Administrationsschutz“ der Konfigurationsseite geändert werden (4–64 Zeichen).
- Konfigurationsdaten, Speichern, Backup, Restore, Marstek-Reset und OTA-Update sind ebenfalls geschützt.
- Die Statusseite (`/`) und Statusdaten (`/data`) sowie die Schaltfunktion (`/switch`) bleiben ohne Anmeldung erreichbar.
- Das Passwort wird in LittleFS gespeichert und in einem vollständigen Backup mitgesichert.
