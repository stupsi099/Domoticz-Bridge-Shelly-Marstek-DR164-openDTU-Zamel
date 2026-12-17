#pragma once

// ==================== HTML HAUPTSEITE (/) ====================
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML>
<html lang="de">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Shelly & PV Domoticz Bridge</title>
  <style>
    body { font-family: Arial, sans-serif; background-color: #121212; color: #ffffff; text-align: center; margin: 0; padding: 20px; }
    .card { background-color: #1e1e1e; border-radius: 12px; padding: 18px; max-width: 460px; margin: 0 auto 16px auto; box-shadow: 0 4px 8px rgba(0,0,0,0.3); text-align: left; }
    .header-card { text-align: center; }
    h1 { font-size: 22px; color: #4caf50; margin: 0 0 4px 0; }
    .sub { font-size: 12px; color: #aaaaaa; }
    .domo-stat { font-size: 12px; margin-top: 6px; padding: 4px 8px; border-radius: 6px; background: #262626; display: inline-block; color: #ffeb3b; }
    .dev-head { display: flex; justify-content: space-between; align-items: center; border-bottom: 1px solid #333; padding-bottom: 8px; margin-bottom: 10px; }
    .dev-title { font-size: 16px; font-weight: bold; color: #ffffff; }
    .dev-ip { font-size: 11px; color: #888888; }
    .badge { font-size: 11px; padding: 3px 8px; border-radius: 6px; font-weight: bold; }
    .badge-ok { background: #1b5e20; color: #a5d6a7; }
    .badge-err { background: #7f0000; color: #ef9a9a; }
    .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-bottom: 10px; }
    .grid-3 { display: grid; grid-template-columns: 1fr 1fr 1fr; gap: 8px; margin-bottom: 10px; }
    .box { background-color: #2a2a2a; padding: 8px 10px; border-radius: 8px; text-align: center; }
    .lbl { font-size: 11px; color: #aaaaaa; }
    .val { font-size: 15px; font-weight: bold; margin-top: 2px; color: #ffffff; }
    .btn-row { display: grid; grid-template-columns: 1fr 1fr; gap: 8px; margin-top: 6px; }
    .btn { background-color: #3a3a3a; color: white; border: none; padding: 10px 12px; border-radius: 8px; font-size: 13px; cursor: pointer; text-align: center; text-decoration: none; display: inline-block; box-sizing: border-box; font-weight: bold; }
    .btn-on { background-color: #2e7d32; color: #ffffff; border: 1px solid #66bb6a; }
    .btn-off { background-color: #424242; color: #cccccc; border: 1px solid #616161; }
    .btn-config { background-color: #1976d2; width: 100%; max-width: 460px; padding: 14px; font-size: 15px; margin-top: 6px; }
    .empty-msg { text-align: center; color: #888888; font-size: 14px; padding: 20px; }
  </style>
</head>
<body>
  <div class="card header-card">
    <h1>Shelly & PV Domoticz Bridge</h1>
    <div class="sub" id="espInfo">Verbinde...</div>
    <div class="domo-stat" id="domoInfo">Domoticz: Warte...</div>
  </div>

  <div id="deviceList"></div>

  <a href="/config" class="btn btn-config">Konfiguration & 16 Geräte-Slots</a>

  <script>
    function toggleCh(slot, ch) {
      fetch(`/local_switch?slot=${slot}&ch=${ch}&cmd=toggle`).then(() => updateData());
    }

    function formatYieldWh(wh) {
      if (wh >= 1000) return (wh / 1000).toFixed(2) + ' kWh';
      return Math.round(wh) + ' Wh';
    }

    function getPwrColor(val, cm, defaultColor) {
      const c = Number(cm || 0);
      if (c === 1) {
        if (val > 0) return '#ef5350';
        if (val < 0) return '#4caf50';
        return '#ffffff';
      }
      if (c === 2) {
        if (val < 0) return '#ef5350';
        if (val > 0) return '#4caf50';
        return '#ffffff';
      }
      return defaultColor || '#ffffff';
    }

    function renderDevices(data) {
      document.getElementById('espInfo').innerText = 'Domoticz IP: ' + (data.domoIp || '--');
      const domoEl = document.getElementById('domoInfo');
      const dStat = data.domoStatus || 'Warte...';
      domoEl.innerText = 'Domoticz: ' + dStat;
      if (dStat.startsWith('Fehler') || dStat.startsWith('Domoticz Ablehnung')) {
        domoEl.style.color = '#ef5350';
      } else {
        domoEl.style.color = '#ffeb3b';
      }

      const container = document.getElementById('deviceList');
      const activeDevs = (data.devices || []).filter(d => d.active);

      if (activeDevs.length === 0) {
        container.innerHTML = '<div class="card empty-msg">Keine Geräte aktiv. Bitte in der Konfiguration einen Slot aktivieren.</div>';
        return;
      }

      let html = '';
      activeDevs.forEach(d => {
        const badgeCls = d.online ? 'badge-ok' : 'badge-err';
        const badgeTxt = d.online ? 'ONLINE' : (d.status || 'OFFLINE');
        const m = d.model;
        const cm = d.cm || 0;
        let subInfo = `${d.ip} (${m})`;
        if (m === 'opendtu_inv' && d.ser) subInfo = `${d.ip} | SN: ${d.ser}`;
        else if (m === 'zamel_mew01') subInfo = d.mqt ? `MQTT: ${d.mqt}` : `MQTT (Port 1883)`;

        html += `<div class="card">
          <div class="dev-head">
            <div>
              <div class="dev-title">#${d.slot} ${d.name}</div>
              <div class="dev-ip">${subInfo}</div>
            </div>
            <span class="badge ${badgeCls}">${badgeTxt}</span>
          </div>`;

        if (m === 'marstek') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">Akku Leistung</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#ffffff')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">Akku SOC</div><div class="val" style="color:#4caf50;">${d.soc >= 0 ? d.soc + ' %' : '--'}</div></div>
          </div>`;
        } else if (m === 'opendtu') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">Solar PV Summe</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#4caf50')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">${d.soc >= 0 ? 'Batterie SOC' : 'Solar PV Summe Tagesertrag'}</div><div class="val">${d.soc >= 0 ? d.soc + ' %' : formatYieldWh(d.en1)}</div></div>
          </div>`;
        } else if (m === 'opendtu_inv') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">WR Leistung</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#4caf50')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">WR Tagesertrag</div><div class="val">${formatYieldWh(d.en1)}</div></div>
          </div>`;
        } else if (m === 'pro3em' || m === '3em_gen1' || m === 'zamel_mew01') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">Gesamt</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#ffffff')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">Zähler</div><div class="val">${(d.en1 / 1000).toFixed(2)} kWh</div></div>
          </div>
          <div class="grid-3">
            <div class="box"><div class="lbl">L1</div><div class="val" style="color:${getPwrColor(d.l1, cm, '#ffffff')};">${d.l1} W</div></div>
            <div class="box"><div class="lbl">L2</div><div class="val" style="color:${getPwrColor(d.l2, cm, '#ffffff')};">${d.l2} W</div></div>
            <div class="box"><div class="lbl">L3</div><div class="val" style="color:${getPwrColor(d.l3, cm, '#ffffff')};">${d.l3} W</div></div>
          </div>`;
        } else if (m === 'gen2_1ch' || m === 'gen1_1ch' || m === 'openbeken') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">Leistung</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#ffffff')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">Zähler</div><div class="val">${(d.en1 / 1000).toFixed(2)} kWh</div></div>
          </div>`;
        } else if (m === 'gen2_2ch' || m === 'gen1_2ch') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">K1 Leistung</div><div class="val" style="color:${getPwrColor(d.pw1, cm, '#ffffff')};">${d.pw1} W</div></div>
            <div class="box"><div class="lbl">K2 Leistung</div><div class="val" style="color:${getPwrColor(d.pw2, cm, '#ffffff')};">${d.pw2} W</div></div>
          </div>`;
        } else if (m === 'gen2_4ch') {
          html += `<div class="grid">
            <div class="box"><div class="lbl">K1 / K2</div><div class="val"><span style="color:${getPwrColor(d.pw1, cm, '#ffffff')};">${d.pw1} W</span> / <span style="color:${getPwrColor(d.pw2, cm, '#ffffff')};">${d.pw2} W</span></div></div>
            <div class="box"><div class="lbl">K3 / K4</div><div class="val"><span style="color:${getPwrColor(d.pw3, cm, '#ffffff')};">${d.pw3} W</span> / <span style="color:${getPwrColor(d.pw4, cm, '#ffffff')};">${d.pw4} W</span></div></div>
          </div>`;
        }

        if (d.volt > 0 || d.temp > -90) {
          html += `<div class="grid">
            <div class="box"><div class="lbl">Spannung / Strom</div><div class="val">${d.volt} V / ${d.curr} A</div></div>
            <div class="box"><div class="lbl">Temp</div><div class="val">${d.temp > -90 ? d.temp + ' °C' : '--'}</div></div>
          </div>`;
        }

        if (m !== 'pro3em' && m !== '3em_gen1' && m !== 'zamel_mew01' && m !== 'marstek' && m !== 'opendtu' && m !== 'opendtu_inv') {
          let chCount = 1;
          if (m === 'gen2_2ch' || m === 'gen1_2ch') chCount = 2;
          else if (m === 'gen2_3ch') chCount = 3;
          else if (m === 'gen2_4ch') chCount = 4;

          const states = [d.st1, d.st2, d.st3, d.st4];
          html += `<div class="btn-row">`;
          for (let c = 0; c < chCount; c++) {
            const isOn = states[c];
            html += `<button class="btn ${isOn ? 'btn-on' : 'btn-off'}" onclick="toggleCh(${d.slot}, ${c})">
              Kanal ${c + 1}: ${isOn ? 'EIN' : 'AUS'}
            </button>`;
          }
          html += `</div>`;
        }

        html += `</div>`;
      });

      container.innerHTML = html;
    }

    function updateData() {
      fetch('/data').then(r => r.json()).then(renderDevices).catch(() => {});
    }

    setInterval(updateData, 3000);
    window.onload = updateData;
  </script>
</body>
</html>
)rawliteral";

// ==================== HTML KONFIGURATIONSSEITE (/config) ====================
const char config_html[] PROGMEM = R"rawliteral(
<!DOCTYPE HTML>
<html lang="de">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Konfiguration - Shelly & PV Domoticz Bridge</title>
  <style>
    body { font-family: Arial, sans-serif; background-color: #121212; color: #ffffff; text-align: center; margin: 0; padding: 20px; }
    .card { background-color: #1e1e1e; border-radius: 12px; padding: 18px; max-width: 460px; margin: 0 auto 16px auto; box-shadow: 0 4px 8px rgba(0,0,0,0.3); }
    h2 { font-size: 16px; color: #cccccc; margin-top: 0; border-bottom: 1px solid #333; padding-bottom: 8px; }
    .row { display: flex; justify-content: space-between; align-items: center; margin-bottom: 8px; background: #2a2a2a; padding: 8px 12px; border-radius: 8px; text-align: left; }
    .row label { font-size: 13px; color: #dddddd; }
    .row input[type="number"], .row input[type="text"], .row input[type="password"], .row select {
      width: 175px; padding: 6px; border-radius: 6px; border: 1px solid #555; background: #121212; color: white; font-size: 13px;
    }
    .row input[type="number"] { width: 85px; text-align: right; }
    .btn { background-color: #3a3a3a; color: white; border: none; padding: 11px 16px; border-radius: 8px; font-size: 14px; cursor: pointer; width: 100%; margin-top: 6px; text-decoration: none; display: inline-block; box-sizing: border-box; }
    .btn-save { background-color: #4caf50; font-weight: bold; }
    .btn-sub { background-color: #2e3b4e; color: #90caf9; font-weight: bold; text-align: left; display: flex; justify-content: space-between; }
    .btn-slot-on { border-left: 4px solid #4caf50; }
    .btn-backup { background-color: #1976d2; font-weight: bold; }
    .btn-restore { background-color: #00897b; font-weight: bold; }
    .btn-ota { background-color: #e65100; font-weight: bold; }
    .btn-reboot { background-color: #b71c1c; font-weight: bold; }
    .btn-marstek-rst { background-color: #c62828; color: #ffffff; font-weight: bold; border: 1px solid #ef5350; margin-top: 8px; }
    .btn-marstek-rst:hover { background-color: #b71c1c; }
    .btn-back { background-color: #424242; max-width: 460px; }
    .fb { font-size: 13px; color: #4caf50; margin-top: 8px; display: none; }
    .info-txt { font-size: 11px; color: #90caf9; margin: 8px 0; text-align: left; background: #1c2836; padding: 8px; border-radius: 6px; border: 1px solid #2e4a6b; word-break: break-all; }
    .sub-section { margin-top: 12px; padding-top: 10px; border-top: 1px solid #333; text-align: left; }
    .sub-label { font-size: 13px; color: #bbbbbb; margin-bottom: 6px; display: block; font-weight: bold; }
    .sec-hdr { font-size: 12px; color: #81c784; font-weight: bold; text-align: left; margin: 10px 0 6px 2px; }
    input[type="file"] { color: #ccc; margin: 6px 0; width: 100%; }
  </style>
</head>
<body>

  <div class="card">
    <h2>Domoticz Server & Intervalle</h2>
    <button type="button" class="btn btn-sub" onclick="toggleBox('domoSub')"><span>Domoticz Einstellungen</span><span>▼</span></button>
    <div id="domoSub" style="display:none; margin-top:10px;">
      <div class="sec-hdr">HTTP-Verbindung</div>
      <div class="row"><label>Domoticz IP:</label><input type="text" id="domoIp" placeholder="192.168.1.20"></div>
      <div class="row"><label>Domoticz HTTP-Port:</label><input type="number" id="domoPort" min="1" max="65535"></div>
      <div class="row"><label>HTTP Benutzer (optional):</label><input type="text" id="domoUser"></div>
      <div class="row"><label>HTTP Passwort (optional):</label><input type="password" id="domoPass" placeholder="Unverändert / '-' löschen"></div>
      <div class="sec-hdr">MQTT-Verbindung</div>
      <div class="row"><label>MQTT Broker IP/Host:</label><input type="text" id="domoMqttIp" placeholder="192.168.1.20"></div>
      <div class="row"><label>MQTT Broker-Port:</label><input type="number" id="domoMqttPort" min="1" max="65535"></div>
      <div class="row"><label>MQTT Benutzer (optional):</label><input type="text" id="domoMqttUser"></div>
      <div class="row"><label>MQTT Passwort (optional):</label><input type="password" id="domoMqttPass" placeholder="Unverändert / '-' löschen"></div>
      <div class="info-txt">Für MQTT-Geräte muss Domoticz mit diesem Broker verbunden sein. Die Bridge nutzt domoticz/in und domoticz/out. MQTT auf Port 1883 ist unverschlüsselt; Zugangsdaten nur in einem vertrauenswürdigen Netzwerk verwenden.</div>
      <div class="row"><label>Geräte Abfrage (Sek.):</label><input type="number" id="pollIntv" min="2" max="3600"></div>
      <div class="row"><label>Domoticz Senden (Sek.):</label><input type="number" id="domoIntv" min="3" max="3600"></div>
      <button class="btn btn-save" onclick="saveDomo()">Domoticz speichern</button>
      <div id="fbDomo" class="fb">Domoticz Einstellungen gespeichert!</div>
    </div>
  </div>

  <div class="card">
    <h2>Geräte-Slots (1 – 16)</h2>
    <div id="slotsContainer"></div>
  </div>

  <div class="card">
    <h2>Passwortschutz</h2>
    <div class="row"><label>Neues Passwort:</label><input type="password" id="adminPass" placeholder="Leer lassen = unverändert"></div>
    <div class="info-txt">Zugang nur mit Passwort. Standardpasswort nach Erstinstallation: password. Hier kannst du ein eigenes Passwort setzen (mindestens 8 Zeichen).</div>
    <button class="btn btn-save" onclick="saveAdminPass()">Passwort speichern</button>
    <div id="fbAdmin" class="fb">Passwort gespeichert!</div>
  </div>

  <div class="card">
    <h2>WLAN & Netzwerk (Neustart)</h2>
    <button type="button" class="btn btn-sub" onclick="toggleBox('netSub')"><span>Netzwerk Einstellungen</span><span>▼</span></button>
    <div id="netSub" style="display:none; margin-top:10px;">
      <div class="row"><label>Hostname (mDNS):</label><input type="text" id="host" placeholder="shelly-bridge"></div>
      <div class="row"><label>WLAN SSID:</label><input type="text" id="ssid"></div>
      <div class="row"><label>WLAN Passwort:</label><input type="password" id="pass" placeholder="Unverändert lassen"></div>
      <div class="row"><label>Statische IP nutzen:</label><input type="checkbox" id="useStat" onchange="toggleStatic()" style="width:20px; height:20px;"></div>
      <div id="staticFields" style="display:none;">
        <div class="row"><label>Feste IP-Adresse:</label><input type="text" id="stIp"></div>
        <div class="row"><label>Gateway:</label><input type="text" id="gw"></div>
        <div class="row"><label>Subnetzmaske:</label><input type="text" id="sn"></div>
        <div class="row"><label>DNS-Server:</label><input type="text" id="dns"></div>
      </div>
      <button class="btn btn-save" onclick="saveNet()">Netzwerk speichern & Neustart</button>
      <div id="fbNet" class="fb">Gespeichert! ESP32 startet neu...</div>
    </div>
  </div>

  <div class="card">
    <h2>Backup & Firmware-Update (OTA) v2.6</h2>
    <button type="button" class="btn btn-sub" onclick="toggleBox('otaSub')"><span>Backup & Firmware-Update</span><span>▼</span></button>
    <div id="otaSub" style="display:none; margin-top:10px;">
      <div class="sub-section" id="systemInfo">
        <span class="sub-label">Systemstatus:</span>
        <div class="info-txt">Laufzeit (Uptime): <b id="sysUptime">Wird geladen ...</b><br>Letzter Neustartgrund: <b id="sysRebootReason">Wird geladen ...</b></div>
        <button type="button" class="btn btn-sub"
style="display:block; width:auto; min-width:190px; margin:8px auto 0;"
onclick="loadSystemStatus()">Status aktualisieren</button>
      </div>
      <a href="/backup" class="btn btn-backup" download="shelly-bridge-backup.json">Konfiguration sichern (.json)</a>
      <div class="sub-section">
        <span class="sub-label">Konfiguration wiederherstellen (.json):</span>
        <form method="POST" action="/restore" enctype="multipart/form-data">
          <input type="file" name="restore" accept=".json" required>
          <button type="submit" class="btn btn-restore">Konfiguration einspielen & Neustart</button>
        </form>
      </div>
      <div class="sub-section">
        <span class="sub-label">Firmware-Update (.bin):</span>
        <form method="POST" action="/update" enctype="multipart/form-data">
          <input type="file" name="update" accept=".bin" required>
          <button type="submit" class="btn btn-ota">Firmware jetzt installieren</button>
        </form>
      </div>
      <div class="sub-section">
        <span class="sub-label">System-Neustart:</span>
        <button type="button" class="btn btn-reboot" onclick="rebootEsp()">ESP32 jetzt neu starten</button>
        <div id="fbReboot" class="fb">ESP32 startet neu... Bitte kurz warten!</div>
      </div>
    </div>
  </div>

    <a href="/" class="btn btn-back">Zurück zur Übersicht</a>

  <script>
    let espIpAddr = window.location.hostname;

    function toggleBox(id) {
      const el = document.getElementById(id);
      el.style.display = (el.style.display === 'none') ? 'block' : 'none';
    }

    function toggleStatic() {
      document.getElementById('staticFields').style.display = document.getElementById('useStat').checked ? 'block' : 'none';
    }

    function buildSlotsUI() {
      let html = '';
      for (let i = 1; i <= 16; i++) {
        html += `<div style="margin-bottom:8px;">
          <button type="button" id="btnSlot${i}" class="btn btn-sub" onclick="toggleBox('slotSub${i}')">
            <span id="lblSlot${i}">Slot ${i}: Deaktiviert</span><span>▼</span>
          </button>
          <div id="slotSub${i}" style="display:none; padding-top:8px;">
            <div class="row"><label>Slot ${i} aktiv:</label><input type="checkbox" id="act_${i}" style="width:20px; height:20px;"></div>
            <div class="row"><label>Gerätename:</label><input type="text" id="name_${i}" placeholder="z.B. Waschmaschine"></div>
            <div class="row">
              <label>Gerätetyp:</label>
              <select id="mod_${i}" onchange="updateSlotFields(${i})">
                <option value="gen2_1ch">Plus / Pro / Gen3 (1-Kanal)</option>
                <option value="gen2_2ch">Plus / Pro (2-Kanal)</option>
                <option value="gen2_3ch">Shelly Pro 3 (3-Kanal Schalter)</option>
                <option value="gen2_4ch">Shelly Pro 4PM (4-Kanal + Leistung)</option>
                <option value="gen1_1ch">Shelly Gen1 (1-Kanal)</option>
                <option value="gen1_2ch">Shelly Gen1 (2-Kanal / 2.5)</option>
                <option value="openbeken">OpenBeken Plug (1-Kanal + Leistung)</option>
                <option value="pro3em">Shelly Pro 3EM (3-Phasen)</option>
                <option value="3em_gen1">Shelly 3EM Gen1 (3-Phasen)</option>
                <option value="zamel_mew01">Zamel MEW-01 (MQTT 3-Phasen)</option>
                <option value="marstek">Marstek Venus (Modbus TCP)</option>
                <option value="opendtu">OpenDTU (Summe aller WR)</option>
                <option value="opendtu_inv">OpenDTU (Einzel-Wechselrichter)</option>
              </select>
            </div>
            <div class="row"><label>Domoticz-Übertragung:</label><select id="dt_${i}" onchange="updateSlotFields(${i})"><option value="http">HTTP</option><option value="mqtt">MQTT</option></select></div>
            <div class="row" id="ipRow_${i}"><label>Geräte IP:</label><input type="text" id="ip_${i}" placeholder="192.168.1.50"></div>
            <div class="row" id="mqtRow_${i}" style="display:none;"><label>MQTT Topic-Prefix (opt.):</label><input type="text" id="mqt_${i}" placeholder="Leer = alle MEW-01"></div>
            <div class="row" id="serRow_${i}" style="display:none;"><label>WR Seriennummer:</label><input type="text" id="ser_${i}" placeholder="z.B. 114184123456"></div>
            <div class="row" id="usrRow_${i}"><label>Benutzer (Gen1/OpenDTU/OBK):</label><input type="text" id="usr_${i}" placeholder="admin"></div>
            <div class="row" id="pwdRow_${i}"><label>Passwort (optional):</label><input type="password" id="pwd_${i}" placeholder="Unverändert / '-' löschen"></div>
            <div class="row" id="invRow_${i}"><label>Vorzeichen umkehren (+/-):</label><input type="checkbox" id="inv_${i}" style="width:20px; height:20px;"></div>
            <div class="row" id="cmRow_${i}">
              <label>Leistungsfarbe (+/-):</label>
              <select id="cm_${i}">
                <option value="0">Aus (Standard)</option>
                <option value="1">+ Rot / - Grün</option>
                <option value="2">- Rot / + Grün</option>
              </select>
            </div>

            <div class="sec-hdr">Domoticz IDX Felder (0 = Aus)</div>
            <div id="grpSw1_${i}" class="row"><label>IDX Schalter K1:</label><input type="number" id="sw1_${i}" min="0"></div>
            <div id="grpSw2_${i}" class="row"><label>IDX Schalter K2:</label><input type="number" id="sw2_${i}" min="0"></div>
            <div id="grpSw3_${i}" class="row"><label>IDX Schalter K3:</label><input type="number" id="sw3_${i}" min="0"></div>
            <div id="grpSw4_${i}" class="row"><label>IDX Schalter K4:</label><input type="number" id="sw4_${i}" min="0"></div>

            <div id="grpPwr1_${i}">
              <div class="row"><label>IDX Leistung K1 / Gesamt (W):</label><input type="number" id="pw1_${i}" min="0"></div>
              <div class="row" id="grpCnt1_${i}"><label id="lblCnt1_${i}">IDX Zähler K1 / Gesamt (W;Wh):</label><input type="number" id="cn1_${i}" min="0"></div>
            </div>
            <div id="grpPwr2_${i}">
              <div class="row"><label>IDX Leistung K2 (W):</label><input type="number" id="pw2_${i}" min="0"></div>
              <div class="row"><label>IDX Zähler K2 (W;Wh):</label><input type="number" id="cn2_${i}" min="0"></div>
            </div>
            <div id="grpPwr34_${i}">
              <div class="row"><label>IDX Leistung K3 (W):</label><input type="number" id="pw3_${i}" min="0"></div>
              <div class="row"><label>IDX Zähler K3 (W;Wh):</label><input type="number" id="cn3_${i}" min="0"></div>
              <div class="row"><label>IDX Leistung K4 (W):</label><input type="number" id="pw4_${i}" min="0"></div>
              <div class="row"><label>IDX Zähler K4 (W;Wh):</label><input type="number" id="cn4_${i}" min="0"></div>
            </div>
            <div id="grp3em_${i}">
              <div class="row"><label>IDX Phase L1 (W):</label><input type="number" id="l1_${i}" min="0"></div>
              <div class="row"><label>IDX Phase L2 (W):</label><input type="number" id="l2_${i}" min="0"></div>
              <div class="row"><label>IDX Phase L3 (W):</label><input type="number" id="l3_${i}" min="0"></div>
            </div>
            <div id="grpSoc_${i}" class="row" style="display:none;"><label>IDX Akku SOC (%):</label><input type="number" id="soc_${i}" min="0"></div>
            <div id="grpVct_${i}">
              <div class="row"><label>IDX Spannung (V):</label><input type="number" id="vlt_${i}" min="0"></div>
              <div class="row" id="grpCur_${i}"><label>IDX Strom (A):</label><input type="number" id="cur_${i}" min="0"></div>
              <div class="row" id="grpTmp_${i}"><label>IDX Temperatur (°C):</label><input type="number" id="tmp_${i}" min="0"></div>
            </div>

            <div id="mqttInfo_${i}" class="info-txt" style="display:none;"></div>
            <div id="urlInfo_${i}" class="info-txt"></div>

            <button type="button" id="btnMarstekRst_${i}" class="btn btn-marstek-rst" style="display:none;" onclick="resetMarstek(${i})">
              Marstek CT-Modus Reset (Smartmeter neu verbinden)
            </button>
            <div id="fbMarstek_${i}" class="fb"></div>

            <button class="btn btn-save" onclick="saveSlot(${i})">Slot ${i} speichern</button>
            <div id="fbSlot${i}" class="fb">Slot ${i} gespeichert!</div>
          </div>
        </div>`;
      }
      document.getElementById('slotsContainer').innerHTML = html;
    }

    function updateSlotFields(i) {
      const m = document.getElementById(`mod_${i}`).value;
      const isMarstek = (m === 'marstek');
      const isZamel = (m === 'zamel_mew01');
      const isObk = (m === 'openbeken');
      const isOdtuSum = (m === 'opendtu');
      const isOdtuInv = (m === 'opendtu_inv');
      const isOdtuAny = (isOdtuSum || isOdtuInv);
      const isGen1 = (m === 'gen1_1ch' || m === 'gen1_2ch' || m === '3em_gen1');
      const is3em = (m === 'pro3em' || m === '3em_gen1' || isZamel);
      const isNoSwitch = (is3em || isMarstek || isOdtuAny);
      const hasCh2 = (m === 'gen2_2ch' || m === 'gen1_2ch' || m === 'gen2_3ch' || m === 'gen2_4ch');
      const hasCh3 = (m === 'gen2_3ch' || m === 'gen2_4ch');
      const hasCh4 = (m === 'gen2_4ch');
      const hasPwr1 = (m !== 'gen2_3ch');
      const hasPwr2 = (m === 'gen2_2ch' || m === 'gen1_2ch' || m === 'gen2_4ch');

      document.getElementById(`ipRow_${i}`).style.display = isZamel ? 'none' : 'flex';
      document.getElementById(`mqtRow_${i}`).style.display = isZamel ? 'flex' : 'none';
      document.getElementById(`serRow_${i}`).style.display = isOdtuInv ? 'flex' : 'none';
      document.getElementById(`usrRow_${i}`).style.display = (isGen1 || isOdtuAny || isObk) ? 'flex' : 'none';
      document.getElementById(`pwdRow_${i}`).style.display = (isMarstek || isZamel) ? 'none' : 'flex';
      document.getElementById(`invRow_${i}`).style.display = hasPwr1 ? 'flex' : 'none';
      document.getElementById(`cmRow_${i}`).style.display = hasPwr1 ? 'flex' : 'none';

      document.getElementById(`lblCnt1_${i}`).innerText = isOdtuAny ? 'IDX Tagesertrag (W;Wh):' : 'IDX Zähler K1 / Gesamt (W;Wh):';

      document.getElementById(`grpSw1_${i}`).style.display = isNoSwitch ? 'none' : 'flex';
      document.getElementById(`grpSw2_${i}`).style.display = hasCh2 ? 'flex' : 'none';
      document.getElementById(`grpSw3_${i}`).style.display = hasCh3 ? 'flex' : 'none';
      document.getElementById(`grpSw4_${i}`).style.display = hasCh4 ? 'flex' : 'none';

      document.getElementById(`grpPwr1_${i}`).style.display = hasPwr1 ? 'block' : 'none';
      document.getElementById(`grpCnt1_${i}`).style.display = isMarstek ? 'none' : 'flex';
      document.getElementById(`grpPwr2_${i}`).style.display = hasPwr2 ? 'block' : 'none';
      document.getElementById(`grpPwr34_${i}`).style.display = hasCh4 ? 'block' : 'none';
      document.getElementById(`grp3em_${i}`).style.display = is3em ? 'block' : 'none';
      document.getElementById(`grpSoc_${i}`).style.display = (isMarstek || isOdtuSum) ? 'flex' : 'none';
      document.getElementById(`grpVct_${i}`).style.display = (isMarstek || isOdtuSum) ? 'none' : 'block';
      document.getElementById(`grpCur_${i}`).style.display = isZamel ? 'none' : 'flex';
      document.getElementById(`grpTmp_${i}`).style.display = (isZamel || isObk) ? 'none' : 'flex';

      document.getElementById(`btnMarstekRst_${i}`).style.display = isMarstek ? 'inline-block' : 'none';

      const mqttBox = document.getElementById(`mqttInfo_${i}`);
      if (isZamel) {
        mqttBox.style.display = 'block';
        mqttBox.innerHTML = `<b>Zamel MEW-01 MQTT-Einrichtung:</b><br>` +
          `Im MEW-01 unter <i>MQTT</i> diese Bridge als Broker eintragen:<br>` +
          `Server: <b>${espIpAddr}</b> | Port: <b>1883</b> (ohne Benutzer/Passwort).<br>` +
          `<i>Hinweis:</i> Bei nur einem MEW-01 kann das Topic-Prefix leer bleiben.`;
      } else {
        mqttBox.style.display = 'none';
      }

      const urlBox = document.getElementById(`urlInfo_${i}`);
      if (isNoSwitch) {
        urlBox.style.display = 'none';
      } else {
        urlBox.style.display = 'block';
        if (document.getElementById(`dt_${i}`).value === 'mqtt') {
          urlBox.innerHTML = `<b>MQTT-Schaltbefehle:</b> Domoticz sendet an <b>domoticz/out</b>. Für dieses Gerät keine HTTP-Action-URL eintragen.`;
        } else {
          let chCount = hasCh4 ? 4 : (hasCh3 ? 3 : (hasCh2 ? 2 : 1));
          let txt = `<b>Domoticz Action-URLs (HTTP-Rückkanal):</b><br>`;
          for (let c = 0; c < chCount; c++) {
            txt += `K${c + 1} EIN: http://${espIpAddr}/switch?slot=${i}&ch=${c}&cmd=on<br>`;
            txt += `K${c + 1} AUS: http://${espIpAddr}/switch?slot=${i}&ch=${c}&cmd=off<br>`;
          }
          urlBox.innerHTML = txt;
        }
      }
    }

    function resetMarstek(i) {
      const ip = document.getElementById(`ip_${i}`).value.trim();
      if (!ip) {
        alert('Bitte zuerst eine Geräte-IP für den Marstek Venus eintragen!');
        return;
      }
      if (!confirm('Marstek CT-Modus über Modbus zurücksetzen (42000 -> 21947, 43000: 0 -> 1)?')) return;

      const fb = document.getElementById(`fbMarstek_${i}`);
      fb.style.color = '#90caf9';
      fb.innerText = 'Sende Modbus-Reset an Marstek...';
      fb.style.display = 'block';

      fetch(`/marstek_reset?slot=${i}&ip=${encodeURIComponent(ip)}`)
        .then(async r => {
          const txt = await r.text();
          fb.style.color = r.ok ? '#4caf50' : '#ef5350';
          fb.innerText = txt;
          setTimeout(() => { fb.style.display = 'none'; }, 5000);
        })
        .catch(() => {
          fb.style.color = '#ef5350';
          fb.innerText = 'Verbindungsfehler zur Bridge!';
          setTimeout(() => { fb.style.display = 'none'; }, 5000);
        });
    }

    function loadConfig() {
      buildSlotsUI();
      fetch('/getconfig').then(r => r.json()).then(d => {
        if (d.espIp && d.espIp !== '0.0.0.0') espIpAddr = d.espIp;

        document.getElementById('domoIp').value = d.domoIp || '';
        document.getElementById('domoPort').value = d.domoPort || 8080;
        document.getElementById('domoUser').value = d.domoUser || '';
        document.getElementById('domoMqttIp').value = d.domoMqttIp || '';
        document.getElementById('domoMqttPort').value = d.domoMqttPort || 1883;
        document.getElementById('domoMqttUser').value = d.domoMqttUser || '';
        document.getElementById('pollIntv').value = d.pollIntv || 5;
        document.getElementById('domoIntv').value = d.domoIntv || 10;

        document.getElementById('host').value = d.host || 'shelly-bridge';
        document.getElementById('ssid').value = d.ssid || '';
        document.getElementById('useStat').checked = !!d.useStat;
        document.getElementById('stIp').value = d.stIp || '';
        document.getElementById('gw').value = d.gw || '';
        document.getElementById('sn').value = d.sn || '';
        document.getElementById('dns').value = d.dns || '';
        toggleStatic();

        if (d.devices) {
          d.devices.forEach((dev, idx) => {
            const i = idx + 1;
            document.getElementById(`act_${i}`).checked = !!dev.act;
            document.getElementById(`name_${i}`).value = dev.name || `Gerät ${i}`;
            document.getElementById(`mod_${i}`).value = dev.mod || 'gen2_1ch';
            document.getElementById(`dt_${i}`).value = dev.dt || 'http';
            document.getElementById(`ip_${i}`).value = dev.ip || '';
            document.getElementById(`mqt_${i}`).value = dev.mqt || '';
            document.getElementById(`ser_${i}`).value = dev.ser || '';
            document.getElementById(`usr_${i}`).value = dev.usr || 'admin';
            document.getElementById(`inv_${i}`).checked = !!dev.inv;
            document.getElementById(`cm_${i}`).value = (dev.cm !== undefined) ? String(dev.cm) : '0';

            document.getElementById(`sw1_${i}`).value = dev.sw1 || 0;
            document.getElementById(`sw2_${i}`).value = dev.sw2 || 0;
            document.getElementById(`sw3_${i}`).value = dev.sw3 || 0;
            document.getElementById(`sw4_${i}`).value = dev.sw4 || 0;
            document.getElementById(`pw1_${i}`).value = dev.pw1 || 0;
            document.getElementById(`cn1_${i}`).value = dev.cn1 || 0;
            document.getElementById(`pw2_${i}`).value = dev.pw2 || 0;
            document.getElementById(`cn2_${i}`).value = dev.cn2 || 0;
            document.getElementById(`pw3_${i}`).value = dev.pw3 || 0;
            document.getElementById(`cn3_${i}`).value = dev.cn3 || 0;
            document.getElementById(`pw4_${i}`).value = dev.pw4 || 0;
            document.getElementById(`cn4_${i}`).value = dev.cn4 || 0;
            document.getElementById(`l1_${i}`).value = dev.l1 || 0;
            document.getElementById(`l2_${i}`).value = dev.l2 || 0;
            document.getElementById(`l3_${i}`).value = dev.l3 || 0;
            document.getElementById(`vlt_${i}`).value = dev.vlt || 0;
            document.getElementById(`cur_${i}`).value = dev.cur || 0;
            document.getElementById(`tmp_${i}`).value = dev.tmp || 0;
            document.getElementById(`soc_${i}`).value = dev.soc || 0;

            const lbl = document.getElementById(`lblSlot${i}`);
            const btn = document.getElementById(`btnSlot${i}`);
            if (dev.act) {
              const info = (dev.mod === 'zamel_mew01') ? (dev.mqt || 'MQTT') : dev.ip;
              lbl.innerText = `Slot ${i}: ${dev.name} (${info})`;
              btn.classList.add('btn-slot-on');
            } else {
              lbl.innerText = `Slot ${i}: ${dev.name} [Aus]`;
              btn.classList.remove('btn-slot-on');
            }

            updateSlotFields(i);
          });
        }
      });
    }

    function saveSlot(i) {
      const act = document.getElementById(`act_${i}`).checked;
      const name = document.getElementById(`name_${i}`).value;
      const mod = document.getElementById(`mod_${i}`).value;
      const ip = document.getElementById(`ip_${i}`).value;
      const mqt = document.getElementById(`mqt_${i}`).value;

      const params = new URLSearchParams({
        slot: i,
        act: act ? '1' : '0',
        name: name,
        mod: mod,
        ip: ip,
        mqt: mqt,
        dt: document.getElementById(`dt_${i}`).value,
        ser: document.getElementById(`ser_${i}`).value,
        usr: document.getElementById(`usr_${i}`).value,
        pwd: document.getElementById(`pwd_${i}`).value,
        inv: document.getElementById(`inv_${i}`).checked ? '1' : '0',
        cm: document.getElementById(`cm_${i}`).value,
        sw1: document.getElementById(`sw1_${i}`).value,
        sw2: document.getElementById(`sw2_${i}`).value,
        sw3: document.getElementById(`sw3_${i}`).value,
        sw4: document.getElementById(`sw4_${i}`).value,
        pw1: document.getElementById(`pw1_${i}`).value,
        cn1: document.getElementById(`cn1_${i}`).value,
        pw2: document.getElementById(`pw2_${i}`).value,
        cn2: document.getElementById(`cn2_${i}`).value,
        pw3: document.getElementById(`pw3_${i}`).value,
        cn3: document.getElementById(`cn3_${i}`).value,
        pw4: document.getElementById(`pw4_${i}`).value,
        cn4: document.getElementById(`cn4_${i}`).value,
        l1: document.getElementById(`l1_${i}`).value,
        l2: document.getElementById(`l2_${i}`).value,
        l3: document.getElementById(`l3_${i}`).value,
        vlt: document.getElementById(`vlt_${i}`).value,
        cur: document.getElementById(`cur_${i}`).value,
        tmp: document.getElementById(`tmp_${i}`).value,
        soc: document.getElementById(`soc_${i}`).value
      });

      fetch('/savedev?' + params.toString()).then(r => {
        if (!r.ok) {
          alert('Fehler beim Speichern im Flash-Speicher!');
          return;
        }
        const lbl = document.getElementById(`lblSlot${i}`);
        const btn = document.getElementById(`btnSlot${i}`);
        if (act) {
          const info = (mod === 'zamel_mew01') ? (mqt || 'MQTT') : ip;
          lbl.innerText = `Slot ${i}: ${name} (${info})`;
          btn.classList.add('btn-slot-on');
        } else {
          lbl.innerText = `Slot ${i}: ${name} [Aus]`;
          btn.classList.remove('btn-slot-on');
        }
        const fb = document.getElementById(`fbSlot${i}`);
        fb.style.display = 'block';
        setTimeout(() => { fb.style.display = 'none'; }, 3000);
      });
    }

    function saveDomo() {
      const params = new URLSearchParams({
        domoIp: document.getElementById('domoIp').value,
        domoPort: document.getElementById('domoPort').value,
        domoUser: document.getElementById('domoUser').value,
        domoPass: document.getElementById('domoPass').value,
        domoMqttIp: document.getElementById('domoMqttIp').value,
        domoMqttPort: document.getElementById('domoMqttPort').value,
        domoMqttUser: document.getElementById('domoMqttUser').value,
        domoMqttPass: document.getElementById('domoMqttPass').value,
        pollIntv: document.getElementById('pollIntv').value,
        domoIntv: document.getElementById('domoIntv').value
      });
      fetch('/savedomo?' + params.toString()).then(r => {
        if (!r.ok) {
          alert('Fehler beim Speichern im Flash-Speicher!');
          return;
        }
        const fb = document.getElementById('fbDomo');
        fb.style.display = 'block';
        setTimeout(() => { fb.style.display = 'none'; }, 3000);
      });
    }

    function saveAdminPass() {
      const p = document.getElementById('adminPass').value;
      if (!p) { alert('Bitte ein neues Passwort eingeben.'); return; }
      fetch('/saveadmin', { method: 'POST', headers: { 'Content-Type': 'application/x-www-form-urlencoded' }, body: 'adminPass=' + encodeURIComponent(p) }).then(r => {
        if (!r.ok) { alert('Passwort konnte nicht gespeichert werden!'); return; }
        document.getElementById('adminPass').value = '';
        document.getElementById('fbAdmin').style.display = 'block';
        alert('Passwort gespeichert.');
      });
    }

    function saveNet() {
      const params = new URLSearchParams({
        host: document.getElementById('host').value,
        ssid: document.getElementById('ssid').value,
        pass: document.getElementById('pass').value,
        useStat: document.getElementById('useStat').checked ? '1' : '0',
        stIp: document.getElementById('stIp').value,
        gw: document.getElementById('gw').value,
        sn: document.getElementById('sn').value,
        dns: document.getElementById('dns').value
      });
      fetch('/savenet?' + params.toString()).then(() => {
        document.getElementById('fbNet').style.display = 'block';
      });
    }

    function loadSystemStatus() {
      fetch('/systemstatus', { cache: 'no-store' }).then(r => {
        if (!r.ok) throw new Error('Status nicht verfügbar');
        return r.json();
      }).then(d => {
        document.getElementById('sysUptime').textContent = d.uptime || '-';
        document.getElementById('sysRebootReason').textContent = d.rebootReason || '-';
      }).catch(() => {
        document.getElementById('sysUptime').textContent = 'Nicht verfügbar';
        document.getElementById('sysRebootReason').textContent = 'Nicht verfügbar';
      });
    }

    function rebootEsp() {
      if (!confirm('Möchtest du den ESP32 wirklich neu starten?')) return;
      fetch('/reboot').then(() => {
        document.getElementById('fbReboot').style.display = 'block';
        setTimeout(() => { window.location.href = '/'; }, 5000);
      });
    }

    window.onload = () => { loadConfig(); loadSystemStatus(); };
  </script>
</body>
</html>
)rawliteral";
