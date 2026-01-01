
#include <Arduino.h>
#include <SPI.h>
#include <MFRC522.h>

#define MODE_PRODUCTION // Uncomment untuk mode produksi (WiFi + API)

#ifdef MODE_PRODUCTION
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#endif

/*
 * ========================================
 * SISTEM ABSENSI RFID (AUDIO ONLY + FULL WEB UI)
 * ========================================
 * Fitur:
 * - Menghilangkan LED & OLED
 * - Buzzer di PIN 15
 * - Perbaikan Logika Scan WiFi (Fix Error -2)
 */

// ==========================================
// PIN DEFINITIONS (from previous code)
// ==========================================
#define BUZZER      15
#define OLED_SDA    16
#define OLED_SCL    17
#define RFID_SS      5
#define RFID_RST    22
#define RFID_SCK    18
#define RFID_MISO   19
#define RFID_MOSI   23
#define LED_1       32
#define LED_2       33
#define LED_3       14

// ==========================================
// KONFIGURASI JARINGAN & SERVER
// ==========================================
#ifdef MODE_PRODUCTION
// Default WiFi credentials
String savedSSID = "Bagas's";
String savedPassword = "07042004";

// Access Point Configuration
const char* AP_SSID = "ESP32_AbsensiSetup";
const char* AP_PASSWORD = "12345678"; 

// Device Identification
const char* DEVICE_CODE = "ESP32-ABSENSI-001";  // Change this for each device
const char* FIRMWARE_VERSION = "1.0.0";

// Server Configuration Defaults
const char* SERVER_IP = "192.168.1.10";           
const int   SERVER_PORT = 8000;                   
const char* DEFAULT_API_PATH = "/api/attendance";

// WiFi Connection Settings
const int WIFI_TIMEOUT_SECONDS = 10;

// Preferences
Preferences preferences;

// Web Server
WebServer server(80);
bool configServerStarted = false;

// State
bool isAPMode = false;
String apiHost = SERVER_IP;
int apiPort = SERVER_PORT;
String apiPath = DEFAULT_API_PATH;
String apiKey = "";

// Registration Mode State
bool isRegistrationMode = false;
String registrationCallbackUrl = "";
String registrationSessionId = "";
unsigned long registrationStartTime = 0;
const int REGISTRATION_TIMEOUT_MS = 30000; // 30 seconds
#endif
// ==========================================

MFRC522 mfrc522(RFID_SS, RFID_RST);

// ========================================
// FUNCTION DECLARATIONS
// ========================================
void setupHardware();
void setupWiFi();
void beep(int duration);
void beepPattern(int times, int duration, int pause);
void beepSuccess();
void beepError();
void beepCritical();
void beepAlert();
String getCardUID();
void processAttendance(String uid);
void sendToAPI(String uid);

#ifdef MODE_PRODUCTION
void startAPMode();
void setupConfigServer();
void handleRoot();
void handleScan();
void handleConnect();
void handleStatus();
void handleApiConfigGet();
void handleApiConfigSave();
void handleIdentify();
void handlePair();
void handleOptions();
void handleRegisterMode();
void sendCorsHeaders();
void loadWiFiCredentials();
void loadApiConfig();
void disableAPIfUnneeded();
void saveWiFiCredentials(String ssid, String password);
void saveApiConfig(String host, int port, String path, String key);
bool tryConnectWiFi(String ssid, String password);
String getWiFiConfigPage();
String scanNetworks();
String normalizeApiPath(String path);
String buildApiUrl();
void sendCardToRegistrationCallback(String uid);
void exitRegistrationMode();
#endif

// ========================================
// SETUP
// ========================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println(F("\n========================================"));
  Serial.println(F("   SISTEM ABSENSI RFID (AUDIO ONLY)"));
  Serial.println(F("========================================"));
  setupHardware();
  SPI.begin(RFID_SCK, RFID_MISO, RFID_MOSI, RFID_SS);
  mfrc522.PCD_Init();
  // Cek Koneksi RC522
  byte v = mfrc522.PCD_ReadRegister(mfrc522.VersionReg);
  Serial.print(F("RC522 Firmware Version: 0x"));
  Serial.println(v, HEX);
  if (v == 0x00 || v == 0xFF) {
    Serial.println(F("[CRITICAL] RC522 Gagal Diinisiasi!"));
    beepCritical(); 
  }
  Serial.println(F("RC522 RFID Reader initialized"));
#ifdef MODE_PRODUCTION
  setupWiFi();
#endif
#ifdef MODE_PRODUCTION
  if (!isAPMode) {
#endif
    beep(100);
    Serial.println(F("\n[READY] Tempelkan kartu RFID...\n"));
#ifdef MODE_PRODUCTION
  }
#endif
}

// ========================================
// MAIN LOOP
// ========================================
void loop() {
#ifdef MODE_PRODUCTION
  if (!isAPMode && WiFi.status() == WL_CONNECTED) {
    disableAPIfUnneeded();
  }
  if (configServerStarted) {
    server.handleClient();
  }
  if (isAPMode) {
    static unsigned long lastBeep = 0;
    if (millis() - lastBeep > 3000) {
      beep(50);
      lastBeep = millis();
    }
    return;
  }
  // Check registration mode timeout
  if (isRegistrationMode) {
    if (millis() - registrationStartTime > REGISTRATION_TIMEOUT_MS) {
      Serial.println(F("[REG] Timeout - kembali ke mode normal"));
      exitRegistrationMode();
    }
  }
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println(F("[WARNING] WiFi Terputus!"));
    beepAlert(); 
    WiFi.reconnect();
    delay(2000); 
    return;
  }
#endif
  if (!mfrc522.PICC_IsNewCardPresent() || !mfrc522.PICC_ReadCardSerial()) {
    return;
  }
  String uid = getCardUID();
  Serial.print(F("[CARD] UID: "));
  Serial.println(uid);
  beep(50);
#ifdef MODE_PRODUCTION
  // If in registration mode, send to callback URL instead of attendance API
  if (isRegistrationMode) {
    Serial.println(F("[REG] Kartu terdeteksi - mengirim ke callback"));
    sendCardToRegistrationCallback(uid);
  } else {
    processAttendance(uid);
  }
#else
  processAttendance(uid);
#endif
  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
  delay(2000);
  Serial.println(F("[READY] Siap scan..."));
}

// ========================================
// IMPLEMENTATION
// ========================================

void setupHardware() {
  pinMode(BUZZER, OUTPUT);
  digitalWrite(BUZZER, LOW);
}

void beep(int duration) {
  digitalWrite(BUZZER, HIGH);
  delay(duration);
  digitalWrite(BUZZER, LOW);
}

void beepPattern(int times, int duration, int pause) {
  for (int i = 0; i < times; i++) {
    beep(duration);
    delay(pause);
  }
}

void beepSuccess() { beepPattern(2, 100, 100); }
void beepError() { beep(1000); }
void beepCritical() { while(true) { beep(200); delay(200); } }
void beepAlert() { beep(500); }

String getCardUID() {
  String uid = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(mfrc522.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();
  return uid;
}

void processAttendance(String uid) {
#ifdef MODE_PRODUCTION
  // POST to /api/scan (scan log)
  if (WiFi.status() != WL_CONNECTED) { Serial.println(F("[ERROR] WiFi not connected")); beepError(); return; }
  HTTPClient http;
  String url = "http://" + apiHost + ":" + String(apiPort) + "/api/scan";
  String payload = "{\"card_uid\":\"" + uid + "\"}";
  Serial.println("[HTTP] POST " + url);
  Serial.println("[HTTP] Payload: " + payload);
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(payload);
  if (code == 200 || code == 201) {
    beepSuccess();
  } else {
    String err = http.getString();
    Serial.print(F("[API ERROR] /api/scan status: "));
    Serial.println(code);
    Serial.print(F("[API ERROR] Response: "));
    Serial.println(err);
    beepError();
  }
  http.end();
#endif
}

#ifdef MODE_PRODUCTION
void loadWiFiCredentials() {
  if (!preferences.begin("wifi", true)) return;
  String storedSSID = preferences.getString("ssid", "");
  String storedPassword = preferences.getString("password", "");
  preferences.end();
  if (storedSSID.length() > 0) {
    savedSSID = storedSSID;
    savedPassword = storedPassword;
  }
}

void saveWiFiCredentials(String ssid, String password) {
  preferences.begin("wifi", false);
  preferences.putString("ssid", ssid);
  preferences.putString("password", password);
  preferences.end();
  savedSSID = ssid;
  savedPassword = password;
}

void loadApiConfig() {
  if (!preferences.begin("api", true)) return;
  apiHost = preferences.getString("host", SERVER_IP);
  apiPort = preferences.getInt("port", SERVER_PORT);
  apiPath = preferences.getString("path", DEFAULT_API_PATH);
  apiKey = preferences.getString("key", "");
  preferences.end();
  apiHost.trim();
  if (apiHost.length() == 0) apiHost = SERVER_IP;
  if (apiPort <= 0) apiPort = SERVER_PORT;
  apiPath = normalizeApiPath(apiPath);
}

void saveApiConfig(String host, int port, String path, String key) {
  host.trim(); key.trim();
  path = normalizeApiPath(path);
  if (host.length() == 0) host = SERVER_IP;
  if (port <= 0) port = SERVER_PORT;
  preferences.begin("api", false);
  preferences.putString("host", host);
  preferences.putInt("port", port);
  preferences.putString("path", path);
  preferences.putString("key", key);
  preferences.end();
  apiHost = host; apiPort = port; apiPath = path; apiKey = key;
}

String normalizeApiPath(String path) {
  path.trim();
  if (path.length() == 0) path = DEFAULT_API_PATH;
  if (!path.startsWith("/")) path = "/" + path;
  return path;
}

String buildApiUrl() {
  return "http://" + apiHost + ":" + String(apiPort) + apiPath;
}

bool tryConnectWiFi(String ssid, String password) {
  if (ssid.length() == 0) return false;
  Serial.print(F("[WiFi] Connecting to: "));
  Serial.println(ssid);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true, true); 
  WiFi.begin(ssid.c_str(), password.c_str());
  int maxAttempts = WIFI_TIMEOUT_SECONDS * 2;
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < maxAttempts) {
    delay(500);
    attempts++;
    if (attempts % 4 == 0) beep(20);
    Serial.print(F("."));
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println(F("\n[WiFi] Connected!"));
    beepSuccess();
    disableAPIfUnneeded(); 
    return true;
  }
  Serial.println(F("\n[WiFi] Connection FAILED!"));
  beepError();
  return false;
}

// === FIX UNTUK ERROR SCAN -2 ===
String scanNetworks() {
  Serial.println(F("[WiFi] Scanning..."));
  // 1. Pastikan mode STA aktif (Gunakan WIFI_AP_STA agar AP tidak mati)
  if ((WiFi.getMode() & WIFI_STA) == 0) {
    WiFi.mode(WIFI_AP_STA);
    delay(100);
  }
  // 2. CRITICAL FIX: Putus koneksi STA (bukan AP) untuk membebaskan radio
  // Error -2 terjadi karena radio sibuk mencoba connect ke SSID lama di background
  WiFi.disconnect(); 
  delay(100);
  WiFi.scanDelete(); // Bersihkan cache
  // 3. Lakukan Scan (Blocking)
  int n = WiFi.scanNetworks(false, false);
  // 4. Retry jika gagal (Error -2 / WIFI_SCAN_FAILED)
  if (n == -2) {
    Serial.println(F("[WiFi] Scan error -2, retrying..."));
    delay(500);
    n = WiFi.scanNetworks(false, false);
  }
  if (n < 0) {
    return "{\"success\":false,\"message\":\"Scan gagal (Kode: " + String(n) + ")\",\"networks\":[]}";
  }
  String json = "{\"success\":true,\"code\":" + String(n) + ",\"message\":\"ok\",\"networks\":";
  String addedSSIDs = "|"; 
  bool first = true;
  json += "[";
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    if (addedSSIDs.indexOf("|" + ssid + "|") >= 0) continue;
    addedSSIDs += ssid + "|";
    if (!first) json += ",";
    first = false;
    json += "{\"ssid\":\"" + ssid + "\",";
    json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    json += "\"secure\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN) + "}";
  }
  json += "]}";
  Serial.print(F("[WiFi] Found ")); Serial.print(n); Serial.println(F(" networks"));
  return json;
}

void setupConfigServer() {
  if (configServerStarted) return;
  server.on("/", handleRoot);
  server.on("/scan", handleScan);
  server.on("/connect", HTTP_POST, handleConnect);
  server.on("/status", handleStatus);
  server.on("/api-config", HTTP_GET, handleApiConfigGet);
  server.on("/api-config", HTTP_POST, handleApiConfigSave);
  // Pairing endpoints for remote device discovery and configuration
  server.on("/identify", HTTP_GET, handleIdentify);
  server.on("/identify", HTTP_OPTIONS, handleOptions);
  server.on("/pair", HTTP_POST, handlePair);
  server.on("/pair", HTTP_OPTIONS, handleOptions);
  // Registration mode endpoint for Quick Scan feature
  server.on("/register-mode", HTTP_GET, handleRegisterMode);
  server.on("/register-mode", HTTP_POST, handleRegisterMode);
  server.on("/register-mode", HTTP_OPTIONS, handleOptions);
  server.begin();
  configServerStarted = true;
}

String getWiFiConfigPage() {
  // HTML sederhana untuk setup WiFi & API
  String html = R"rawliteral(
<!DOCTYPE html>
<html lang="id">
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1.0">
  <title>Setup ESP32</title>
  <style>
    body { font-family: sans-serif; background: #f4f4f4; margin: 0; padding: 0; }
    .container { max-width: 350px; margin: 40px auto; background: #fff; border-radius: 8px; box-shadow: 0 2px 8px #0001; padding: 24px; }
    h2 { text-align: center; color: #333; }
    label { display: block; margin-top: 12px; color: #222; }
    input, button, select { width: 100%; padding: 8px; margin-top: 4px; margin-bottom: 10px; border-radius: 4px; border: 1px solid #ccc; box-sizing: border-box; }
    button { background: #4f46e5; color: #fff; border: none; font-weight: bold; cursor: pointer; }
    button:active { background: #3730a3; }
    .msg { color: #b91c1c; background: #fee2e2; border-radius: 4px; padding: 8px; margin-bottom: 10px; display: none; }
    .wifi-list { margin-bottom: 10px; }
    .wifi-item { padding: 6px; border-bottom: 1px solid #eee; cursor: pointer; }
    .wifi-item:hover { background: #f0f0ff; }
  </style>
</head>
<body>
  <div class="container">
    <h2>Setup Absensi</h2>
    <div id="msg" class="msg"></div>
    <button onclick="scanWifi()">Scan WiFi</button>
    <div id="wifi-list" class="wifi-list"></div>
    <label>Nama WiFi</label>
    <input id="ssid" type="text" placeholder="SSID">
    <label>Password</label>
    <input id="pass" type="password" placeholder="Password">
    <button onclick="connectWifi()">Hubungkan WiFi</button>
    <hr>
    <label>API Host (IP Server)</label>
    <input id="host" type="text" placeholder="192.168.1.10">
    <label>Port</label>
    <input id="port" type="number" placeholder="8000">
    <label>API Path</label>
    <input id="path" type="text" placeholder="/api/attendance">
    <label>API Key</label>
    <input id="key" type="password" placeholder="Key (jika ada)">
    <button onclick="saveApi()" style="background:#333;">Simpan API</button>
  </div>
  <script>
    function showMsg(t) {
      var m = document.getElementById('msg');
      m.innerText = t; m.style.display = t ? 'block' : 'none';
    }
    function scanWifi() {
      showMsg('Scanning...');
      fetch('/scan').then(r=>r.json()).then(d=>{
        var w = document.getElementById('wifi-list');
        w.innerHTML = '';
        if (d.networks && d.networks.length) {
          d.networks.forEach(n => {
            var div = document.createElement('div');
            div.className = 'wifi-item';
            div.innerText = n.ssid + ' (' + n.rssi + ' dBm)';
            div.onclick = function() {
              document.getElementById('ssid').value = n.ssid;
              document.getElementById('pass').focus();
            };
            w.appendChild(div);
          });
        } else {
          w.innerHTML = '<div style="color:#888">Tidak ada WiFi ditemukan</div>';
        }
        showMsg('');
      }).catch(e=>showMsg('Scan error: ' + e));
    }
    function connectWifi() {
      var s = document.getElementById('ssid').value;
      var p = document.getElementById('pass').value;
      if (!s) return showMsg('SSID kosong');
      showMsg('Menghubungkan...');
      fetch('/connect', {
        method: 'POST',
        headers: {'Content-Type':'application/x-www-form-urlencoded'},
        body: `ssid=${encodeURIComponent(s)}&password=${encodeURIComponent(p)}`
      }).then(r=>r.json()).then(d=>{
        if (d.success) showMsg('Berhasil! IP: ' + d.ip);
        else showMsg('Gagal: ' + d.message);
      }).catch(e=>showMsg('Error: ' + e));
    }
    function saveApi() {
      var h = document.getElementById('host').value;
      var p = document.getElementById('port').value;
      var u = document.getElementById('path').value;
      var k = document.getElementById('key').value;
      if (!h) return showMsg('Host kosong');
      showMsg('Menyimpan...');
      fetch('/api-config', {
        method: 'POST',
        headers: {'Content-Type':'application/x-www-form-urlencoded'},
        body: `host=${h}&port=${p}&path=${u}&key=${k}`
      }).then(r=>r.json()).then(d=>{
        showMsg(d.success ? 'Tersimpan!' : 'Gagal');
      }).catch(e=>showMsg('Error: ' + e));
    }
    // Load API config on page load
    window.onload = function() {
      fetch('/status').then(r=>r.json()).then(d=>{
        if(d.api_host) document.getElementById('host').value = d.api_host;
        if(d.api_port) document.getElementById('port').value = d.api_port;
        if(d.api_path) document.getElementById('path').value = d.api_path;
      });
    }
  </script>
</body>
</html>
)rawliteral";
  return html;
}

void handleRoot() { server.send(200, "text/html", getWiFiConfigPage()); }
void handleScan() { server.send(200, "application/json", scanNetworks()); }

void handleConnect() {
  String s = server.arg("ssid"); String p = server.arg("password");
  beep(50);
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  WiFi.begin(s.c_str(), p.c_str());
  int t=0; while(WiFi.status()!=WL_CONNECTED && t<20){ delay(500); t++; }
  if(WiFi.status()==WL_CONNECTED){
    saveWiFiCredentials(s, p);
    server.send(200, "application/json", "{\"success\":true,\"ip\":\""+WiFi.localIP().toString()+"\"}");
    beepSuccess();
    delay(2000); isAPMode=false; disableAPIfUnneeded();
  } else {
    server.send(200, "application/json", "{\"success\":false,\"message\":\"Gagal konek\"}");
    beepError();
  }
}

void handleStatus() {
  String k = apiKey.length()>0 ? "****" : "";
  server.send(200, "application/json", "{\"api_host\":\""+apiHost+"\",\"api_port\":"+String(apiPort)+",\"api_path\":\""+apiPath+"\"}");
}

void handleApiConfigGet() { handleStatus(); }

void handleApiConfigSave() {
  String h=server.arg("host"), p=server.arg("port"), u=server.arg("path"), k=server.arg("key");
  if(k.length()==0) k=apiKey;
  saveApiConfig(h, p.toInt(), u, k);
  server.send(200, "application/json", "{\"success\":true}");
}

void disableAPIfUnneeded() {
  if((WiFi.getMode() & WIFI_AP) && !isAPMode && WiFi.status()==WL_CONNECTED) {
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
  }
}

void startAPMode() {
  Serial.println(F("[AP] START"));
  isAPMode = true;
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  setupConfigServer();
  Serial.println(WiFi.softAPIP());
  beepPattern(3, 100, 100);
}

void setupWiFi() {
  loadWiFiCredentials(); loadApiConfig();
  WiFi.mode(WIFI_STA); WiFi.disconnect();
  setupConfigServer();
  if(tryConnectWiFi(savedSSID, savedPassword)) return;
  startAPMode();
}

// Card registration mode: POST to /api/cards with UID and owner
void sendToAPI(String uid, String owner = "") {
  if (WiFi.status() != WL_CONNECTED) { beepError(); return; }
  HTTPClient http;
  String url;
  String payload;
  if (owner.length() > 0) {
    // Registration mode: /api/cards
    url = "http://" + apiHost + ":" + String(apiPort) + "/api/cards";
    payload = "{\"uid\":\"" + uid + "\",\"owner\":\"" + owner + "\"}";
  } else {
    // Scan log: /api/scan
    url = "http://" + apiHost + ":" + String(apiPort) + "/api/scan";
    payload = "{\"card_uid\":\"" + uid + "\"}";
  }
  Serial.println("[HTTP] POST " + url);
  Serial.println("[HTTP] Payload: " + payload);
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  int code = http.POST(payload);
  if (code == 200 || code == 201) {
    beepSuccess();
  } else {
    String err = http.getString();
    Serial.print(F("[API ERROR] "));
    Serial.print(url);
    Serial.print(F(" status: "));
    Serial.println(code);
    Serial.print(F("[API ERROR] Response: "));
    Serial.println(err);
    beepError();
  }
  http.end();
}

// ========================================
// CORS & PAIRING ENDPOINTS
// ========================================

void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type, X-Requested-With");
  server.sendHeader("Access-Control-Max-Age", "86400");
}

void handleOptions() {
  sendCorsHeaders();
  server.send(204);
}

void handleIdentify() {
  sendCorsHeaders();
  String ip = WiFi.localIP().toString();
  String json = "{";
  json += "\"success\":true,";
  json += "\"device_code\":\"" + String(DEVICE_CODE) + "\",";
  json += "\"firmware_version\":\"" + String(FIRMWARE_VERSION) + "\",";
  json += "\"ip_address\":\"" + ip + "\",";
  json += "\"api_host\":\"" + apiHost + "\",";
  json += "\"api_port\":" + String(apiPort) + ",";
  json += "\"api_path\":\"" + apiPath + "\",";
  json += "\"has_api_key\":" + String(apiKey.length() > 0 ? "true" : "false") + ",";
  json += "\"is_configured\":" + String((apiHost.length() > 0 && apiKey.length() > 0) ? "true" : "false");
  json += "}";
  Serial.println(F("[Identify] Device identified by remote client"));
  server.send(200, "application/json", json);
}

void handlePair() {
  sendCorsHeaders();
  // Parse incoming pairing data
  String newHost = server.arg("host");
  String newPort = server.arg("port");
  String newPath = server.arg("path");
  String newKey = server.arg("key");
  // Validate required fields
  if (newHost.length() == 0 || newKey.length() == 0) {
    server.send(400, "application/json", "{\"success\":false,\"message\":\"Missing required fields (host, key)\"}");
    return;
  }
  // Parse port with default
  int port = newPort.length() > 0 ? newPort.toInt() : 8000;
  if (port <= 0 || port > 65535) port = 8000;
  // Normalize path
  if (newPath.length() == 0) newPath = "/api/attendance";
  // Save the new configuration
  saveApiConfig(newHost, port, newPath, newKey);
  Serial.println(F("[Pair] Device paired with new configuration:"));
  Serial.print(F("  Host: ")); Serial.println(apiHost);
  Serial.print(F("  Port: ")); Serial.println(apiPort);
  Serial.print(F("  Path: ")); Serial.println(apiPath);
  Serial.println(F("  Key: ****"));
  beepSuccess();
  String json = "{";
  json += "\"success\":true,";
  json += "\"message\":\"Device paired successfully\",";
  json += "\"device_code\":\"" + String(DEVICE_CODE) + "\",";
  json += "\"configured_host\":\"" + apiHost + "\",";
  json += "\"configured_port\":" + String(apiPort) + ",";
  json += "\"configured_path\":\"" + apiPath + "\"";
  json += "}";
  server.send(200, "application/json", json);
}

// ========================================
// REGISTRATION MODE FUNCTIONS
// ========================================

// Registration mode: expects ?owner=... in the request
void handleRegisterMode() {
  sendCorsHeaders();
  String owner = server.arg("owner");
  if (owner.length() == 0) {
    server.send(400, "application/json", "{\"success\":false,\"message\":\"Missing owner\"}");
    return;
  }
  isRegistrationMode = true;
  registrationCallbackUrl = ""; // Not used
  registrationSessionId = owner;
  registrationStartTime = millis();
  Serial.println(F("[REG] Entering registration mode"));
  Serial.print(F("[REG] Owner: ")); Serial.println(owner);
  beepPattern(3, 50, 50);
  String json = "{";
  json += "\"success\":true,";
  json += "\"message\":\"Registration mode activated\",";
  json += "\"device_code\":\"" + String(DEVICE_CODE) + "\",";
  json += "\"owner\":\"" + owner + "\",";
  json += "\"timeout_ms\":" + String(REGISTRATION_TIMEOUT_MS);
  json += "}";
  server.send(200, "application/json", json);
}

void sendCardToRegistrationCallback(String uid) {
  // Use registrationSessionId as owner
  String owner = registrationSessionId;
  Serial.print(F("[REG] Registering card UID: "));
  Serial.print(uid);
  Serial.print(F(" for owner: "));
  Serial.println(owner);
  sendToAPI(uid, owner);
  exitRegistrationMode();
}

void exitRegistrationMode() {
  isRegistrationMode = false;
  registrationCallbackUrl = "";
  registrationSessionId = "";
  registrationStartTime = 0;
  Serial.println(F("[REG] Exited registration mode"));
  beep(100);
}
#endif
