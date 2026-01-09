/*
  WMBUS Scanner - ESP32-S3 + CC1101
  Multi-frequency wMBUS 868MHz scanner with web interface
  
  wMBUS Header (unencrypted):
  [0]    = Length
  [1]    = C-field (frame type)
  [2-3]  = Manufacturer ID (2 bytes)
  [4-7]  = Device ID / Serial (4 bytes, little-endian)
  [8]    = Version
  [9]    = Device Type
  
  GitHub: https://github.com/YOUR_USERNAME/wmbus-scanner
*/

#include <Arduino.h>
#include <SPI.h>
#include <WiFi.h>
#include <WebServer.h>
#include <map>
#include <vector>

// ==================== CONFIGURATION ====================
// WiFi credentials - CHANGE THESE!
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

// Static IP configuration - adjust for your network
IPAddress staticIP(192, 168, 1, 130);
IPAddress gateway(192, 168, 1, 1);
IPAddress subnet(255, 255, 255, 0);
IPAddress dns(192, 168, 1, 1);

// ==================== CC1101 PINS ====================
#define PIN_CS   10
#define PIN_SCK  12
#define PIN_MISO 13
#define PIN_MOSI 11
#define PIN_GDO0 5
#define PIN_GDO2 6

// ==================== MULTI-FREQUENCY SCANNING ====================
// wMBUS frequencies in Europe (868 MHz band)
struct FreqConfig {
  const char* name;
  uint8_t freq2;
  uint8_t freq1;
  uint8_t freq0;
};

const FreqConfig WMBUS_FREQUENCIES[] = {
  {"868.95 MHz (T1/C1)", 0x21, 0x65, 0x6A},  // wMBUS T1/C1 mode (main)
  {"868.30 MHz (S1)",    0x21, 0x62, 0x76},  // wMBUS S1 mode  
  {"868.25 MHz",         0x21, 0x61, 0xF3},  // Alternative
  {"868.35 MHz",         0x21, 0x63, 0x09},  // Alternative
  {"868.50 MHz",         0x21, 0x64, 0x62},  // Alternative
  {"868.00 MHz",         0x21, 0x61, 0x24},  // Alternative
};
const int NUM_FREQUENCIES = sizeof(WMBUS_FREQUENCIES) / sizeof(WMBUS_FREQUENCIES[0]);

int currentFreqIndex = 0;
unsigned long lastFreqChange = 0;
const unsigned long FREQ_DWELL_TIME = 2000; // 2 seconds per frequency

SPIClass radioSPI(HSPI);
WebServer server(80);

// ==================== DEVICE STRUCTURE ====================
struct WMBusDevice {
  uint32_t id;
  String manufacturer;
  uint8_t version;
  uint8_t deviceType;
  int rssi;
  int lqi;
  unsigned long lastSeen;
  int frameCount;
  String lastHex;
  int freqIndex;
};

std::map<uint32_t, WMBusDevice> devices;
unsigned long totalFrames = 0;
unsigned long startTime = 0;

// ==================== CC1101 FUNCTIONS ====================
inline void csLow()  { digitalWrite(PIN_CS, LOW); }
inline void csHigh() { digitalWrite(PIN_CS, HIGH); }

uint8_t ccXfer(uint8_t b) { 
  return radioSPI.transfer(b); 
}

void ccWrite(uint8_t reg, uint8_t value) {
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(reg);
  ccXfer(value);
  radioSPI.endTransaction();
  csHigh();
}

uint8_t ccRead(uint8_t reg) {
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(reg | 0x80);
  uint8_t v = ccXfer(0);
  radioSPI.endTransaction();
  csHigh();
  return v;
}

uint8_t ccStatusRead(uint8_t reg) {
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(reg | 0xC0);
  uint8_t v = ccXfer(0);
  radioSPI.endTransaction();
  csHigh();
  return v;
}

void ccStrobe(uint8_t cmd) {
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(cmd);
  radioSPI.endTransaction();
  csHigh();
}

void ccReset() {
  csHigh();
  delayMicroseconds(5);
  csLow();
  delayMicroseconds(10);
  csHigh();
  delayMicroseconds(45);
  
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(0x30); // SRES
  radioSPI.endTransaction();
  csHigh();
  delay(10);
}

// ==================== CC1101 INIT for wMBUS ====================
void ccInitWMBUS_T1() {
  ccReset();
  
  // Base configuration for wMBUS T-mode
  ccWrite(0x00, 0x06);  // IOCFG2 - GDO2 sync word
  ccWrite(0x02, 0x06);  // IOCFG0 - GDO0 sync word
  
  // Frequency 868.95 MHz (Europe wMBUS)
  ccWrite(0x0D, 0x21);  // FREQ2
  ccWrite(0x0E, 0x65);  // FREQ1  
  ccWrite(0x0F, 0x6A);  // FREQ0
  
  // Modem config
  ccWrite(0x10, 0x5B);  // MDMCFG4 - channel bandwidth
  ccWrite(0x11, 0xF8);  // MDMCFG3 - data rate
  ccWrite(0x12, 0x03);  // MDMCFG2 - 2-FSK, 16/16 sync
  ccWrite(0x13, 0x22);  // MDMCFG1
  ccWrite(0x14, 0xF8);  // MDMCFG0
  
  ccWrite(0x15, 0x47);  // DEVIATN - frequency deviation
  
  ccWrite(0x18, 0x18);  // MCSM0 - auto calibration
  ccWrite(0x19, 0x1D);  // FOCCFG
  ccWrite(0x1A, 0x1C);  // BSCFG
  
  ccWrite(0x1B, 0xC7);  // AGCCTRL2
  ccWrite(0x1C, 0x00);  // AGCCTRL1
  ccWrite(0x1D, 0xB2);  // AGCCTRL0
  
  ccWrite(0x21, 0xB6);  // FREND1
  ccWrite(0x22, 0x10);  // FREND0
  
  ccWrite(0x23, 0xEA);  // FSCAL3
  ccWrite(0x24, 0x2A);  // FSCAL2
  ccWrite(0x25, 0x00);  // FSCAL1
  ccWrite(0x26, 0x1F);  // FSCAL0
  
  // Packet config - variable length, no CRC (wMBUS has own CRC)
  ccWrite(0x06, 0xFF);  // PKTLEN - max length
  ccWrite(0x07, 0x04);  // PKTCTRL1
  ccWrite(0x08, 0x45);  // PKTCTRL0 - variable length, whitening
  
  delay(5);
  ccStrobe(0x36);  // SIDLE
  ccStrobe(0x3A);  // SFRX - flush RX
  ccStrobe(0x34);  // SRX - enter RX
}

// ==================== FREQUENCY CHANGE ====================
void setFrequency(int freqIndex) {
  if (freqIndex < 0 || freqIndex >= NUM_FREQUENCIES) return;
  
  ccStrobe(0x36);  // SIDLE
  ccStrobe(0x3A);  // SFRX - flush RX
  
  ccWrite(0x0D, WMBUS_FREQUENCIES[freqIndex].freq2);  // FREQ2
  ccWrite(0x0E, WMBUS_FREQUENCIES[freqIndex].freq1);  // FREQ1  
  ccWrite(0x0F, WMBUS_FREQUENCIES[freqIndex].freq0);  // FREQ0
  
  delay(2);
  ccStrobe(0x34);  // SRX - enter RX
  
  currentFreqIndex = freqIndex;
  lastFreqChange = millis();
}

void nextFrequency() {
  int nextIndex = (currentFreqIndex + 1) % NUM_FREQUENCIES;
  setFrequency(nextIndex);
  Serial.print(">>> Switched to: ");
  Serial.println(WMBUS_FREQUENCIES[currentFreqIndex].name);
}

// ==================== wMBUS HEADER DECODING ====================
String decodeManufacturer(uint16_t mfr) {
  char c1 = ((mfr >> 10) & 0x1F) + 'A' - 1;
  char c2 = ((mfr >> 5) & 0x1F) + 'A' - 1;
  char c3 = (mfr & 0x1F) + 'A' - 1;
  
  if (c1 < 'A' || c1 > 'Z') c1 = '?';
  if (c2 < 'A' || c2 > 'Z') c2 = '?';
  if (c3 < 'A' || c3 > 'Z') c3 = '?';
  
  char buf[4] = {c1, c2, c3, 0};
  return String(buf);
}

String getDeviceTypeName(uint8_t type) {
  switch(type) {
    case 0x00: return "Other";
    case 0x01: return "Oil";
    case 0x02: return "Electricity";
    case 0x03: return "Gas";
    case 0x04: return "Heat";
    case 0x05: return "Steam";
    case 0x06: return "Warm Water";
    case 0x07: return "Water";
    case 0x08: return "Heat Cost";
    case 0x09: return "Compressed Air";
    case 0x0A: return "Cooling Load (out)";
    case 0x0B: return "Cooling Load (in)";
    case 0x0C: return "Heat (in)";
    case 0x0D: return "Heat/Cooling";
    case 0x0E: return "Bus/System";
    case 0x0F: return "Unknown";
    case 0x15: return "Hot Water";
    case 0x16: return "Cold Water";
    case 0x17: return "Dual Water";
    case 0x18: return "Pressure";
    case 0x19: return "A/D Converter";
    case 0x1A: return "Smoke Detector";
    case 0x1B: return "Room Sensor";
    case 0x1C: return "Gas Detector";
    case 0x20: return "Breaker";
    case 0x21: return "Valve";
    case 0x25: return "Customer Unit";
    case 0x28: return "Waste Water";
    case 0x29: return "Garbage";
    case 0x37: return "Radio Converter";
    default: return "Type 0x" + String(type, HEX);
  }
}

// ==================== FRAME PARSING ====================
bool parseWMBusFrame(uint8_t* data, int len, WMBusDevice& dev) {
  if (len < 10) return false;
  
  uint8_t frameLen = data[0];
  if (frameLen > len - 1) return false;
  
  uint8_t cField = data[1];
  
  uint16_t mfrId = data[2] | (data[3] << 8);
  uint32_t deviceId = data[4] | (data[5] << 8) | (data[6] << 16) | (data[7] << 24);
  uint8_t version = data[8];
  uint8_t devType = data[9];
  
  if (deviceId == 0 || deviceId == 0xFFFFFFFF) return false;
  if (mfrId == 0 || mfrId == 0xFFFF) return false;
  
  dev.id = deviceId;
  dev.manufacturer = decodeManufacturer(mfrId);
  dev.version = version;
  dev.deviceType = devType;
  
  return true;
}

// ==================== WEB PAGE ====================
void handleRoot() {
  String html = R"(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta http-equiv="refresh" content="5">
  <title>wMBUS Scanner</title>
  <style>
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body { 
      font-family: -apple-system, BlinkMacSystemFont, 'Segoe UI', Roboto, sans-serif;
      background: #1a1a2e; color: #eee; padding: 20px;
    }
    h1 { color: #00d9ff; margin-bottom: 10px; }
    .stats { 
      background: #16213e; padding: 15px; border-radius: 8px; 
      margin-bottom: 20px; display: flex; gap: 30px; flex-wrap: wrap;
    }
    .stat { text-align: center; }
    .stat-value { font-size: 2em; color: #00d9ff; font-weight: bold; }
    .stat-label { color: #888; font-size: 0.9em; }
    table { 
      width: 100%; border-collapse: collapse; 
      background: #16213e; border-radius: 8px; overflow: hidden;
    }
    th { background: #0f3460; color: #00d9ff; padding: 12px; text-align: left; }
    td { padding: 10px 12px; border-bottom: 1px solid #0f3460; }
    tr:hover { background: #1f4068; }
    .device-id { font-family: monospace; font-size: 1.1em; color: #00ff88; }
    .mfr { color: #ff6b6b; font-weight: bold; }
    .type { color: #ffd93d; }
    .rssi { color: #6bcb77; }
    .time { color: #888; font-size: 0.85em; }
    .online { color: #00ff88; }
    .offline { color: #ff6b6b; }
  </style>
</head>
<body>
  <h1>📡 wMBUS Multi-Frequency Scanner</h1>
  <div class="stats">
    <div class="stat">
      <div class="stat-value" style="color:#ff6b6b">)";
  
  html += String(WMBUS_FREQUENCIES[currentFreqIndex].name);
  html += R"(</div>
      <div class="stat-label">Frequency</div>
    </div>
    <div class="stat">
      <div class="stat-value">)";
  
  html += String(devices.size());
  html += R"(</div>
      <div class="stat-label">Devices</div>
    </div>
    <div class="stat">
      <div class="stat-value">)";
  html += String(totalFrames);
  html += R"(</div>
      <div class="stat-label">Frames</div>
    </div>
    <div class="stat">
      <div class="stat-value">)";
  html += String((millis() - startTime) / 1000);
  html += R"(s</div>
      <div class="stat-label">Uptime</div>
    </div>
    <div class="stat">
      <div class="stat-value">)";
  html += WiFi.localIP().toString();
  html += R"(</div>
      <div class="stat-label">IP</div>
    </div>
  </div>
  
  <table>
    <tr>
      <th>ID</th>
      <th>Manufacturer</th>
      <th>Type</th>
      <th>Version</th>
      <th>RSSI</th>
      <th>Freq.</th>
      <th>Frames</th>
      <th>Last Seen</th>
    </tr>)";

  unsigned long now = millis();
  
  for (auto& pair : devices) {
    WMBusDevice& d = pair.second;
    unsigned long age = (now - d.lastSeen) / 1000;
    String statusClass = (age < 60) ? "online" : "offline";
    
    String freqName = (d.freqIndex >= 0 && d.freqIndex < NUM_FREQUENCIES) 
                      ? String(WMBUS_FREQUENCIES[d.freqIndex].name).substring(0, 10)
                      : "?";
    
    html += "<tr>";
    html += "<td class='device-id'>" + String(d.id) + "</td>";
    html += "<td class='mfr'>" + d.manufacturer + "</td>";
    html += "<td class='type'>" + getDeviceTypeName(d.deviceType) + "</td>";
    html += "<td>" + String(d.version) + "</td>";
    html += "<td class='rssi'>" + String(d.rssi) + " dBm</td>";
    html += "<td style='font-size:0.8em'>" + freqName + "</td>";
    html += "<td>" + String(d.frameCount) + "</td>";
    html += "<td class='time " + statusClass + "'>" + String(age) + "s ago</td>";
    html += "</tr>";
  }
  
  html += R"(
  </table>
  <p style="margin-top:20px; color:#666; font-size:0.9em;">
    Page refreshes every 5 seconds. Multi-Frequency Scanner (6 frequencies, 2s/freq).
  </p>
</body>
</html>)";

  server.send(200, "text/html", html);
}

void handleJson() {
  String json = "{\"devices\":[";
  bool first = true;
  
  for (auto& pair : devices) {
    WMBusDevice& d = pair.second;
    if (!first) json += ",";
    first = false;
    
    json += "{";
    json += "\"id\":" + String(d.id) + ",";
    json += "\"manufacturer\":\"" + d.manufacturer + "\",";
    json += "\"type\":\"" + getDeviceTypeName(d.deviceType) + "\",";
    json += "\"typeCode\":" + String(d.deviceType) + ",";
    json += "\"version\":" + String(d.version) + ",";
    json += "\"rssi\":" + String(d.rssi) + ",";
    json += "\"frameCount\":" + String(d.frameCount) + ",";
    json += "\"lastSeen\":" + String(d.lastSeen) + ",";
    json += "\"hex\":\"" + d.lastHex + "\"";
    json += "}";
  }
  
  json += "],\"totalFrames\":" + String(totalFrames);
  json += ",\"uptime\":" + String((millis() - startTime) / 1000);
  json += "}";
  
  server.send(200, "application/json", json);
}

void handleClear() {
  devices.clear();
  totalFrames = 0;
  server.send(200, "text/plain", "Cleared");
}

// ==================== HEX CONVERSION ====================
String toHex(uint8_t* data, int len) {
  String hex;
  hex.reserve(len * 2);
  for (int i = 0; i < len && i < 64; i++) {
    if (data[i] < 16) hex += "0";
    hex += String(data[i], HEX);
  }
  return hex;
}

int calculateRSSI(uint8_t raw) {
  int rssi;
  if (raw >= 128) {
    rssi = (raw - 256) / 2 - 74;
  } else {
    rssi = raw / 2 - 74;
  }
  return rssi;
}

// ==================== SETUP ====================
void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println("\n\n=== wMBUS Scanner ===");
  
  // CC1101 pins
  pinMode(PIN_CS, OUTPUT);
  digitalWrite(PIN_CS, HIGH);
  pinMode(PIN_GDO0, INPUT);
  pinMode(PIN_GDO2, INPUT);
  
  // SPI
  radioSPI.begin(PIN_SCK, PIN_MISO, PIN_MOSI, PIN_CS);
  
  // Init CC1101
  ccInitWMBUS_T1();
  Serial.println("CC1101 initialized for wMBUS Multi-Frequency Scanning");
  Serial.print("Scanning ");
  Serial.print(NUM_FREQUENCIES);
  Serial.println(" frequencies:");
  for (int i = 0; i < NUM_FREQUENCIES; i++) {
    Serial.print("  - ");
    Serial.println(WMBUS_FREQUENCIES[i].name);
  }
  Serial.print("Dwell time: ");
  Serial.print(FREQ_DWELL_TIME);
  Serial.println(" ms per frequency");
  
  lastFreqChange = millis();
  
  // WiFi with static IP
  Serial.print("Connecting to WiFi: ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.config(staticIP, gateway, subnet, dns);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  
  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }
  
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected!");
    Serial.print("Static IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi failed - starting AP mode");
    WiFi.softAP("WMBUS-Scanner", "scanner123");
    Serial.print("AP IP: ");
    Serial.println(WiFi.softAPIP());
  }
  
  // Web server
  server.on("/", handleRoot);
  server.on("/json", handleJson);
  server.on("/clear", handleClear);
  server.begin();
  Serial.println("Web server started on port 80");
  
  startTime = millis();
  Serial.println("Scanning...\n");
}

// ==================== LOOP ====================
void loop() {
  server.handleClient();
  
  // Frequency hopping
  if (millis() - lastFreqChange >= FREQ_DWELL_TIME) {
    nextFrequency();
  }
  
  // Check FIFO for data
  uint8_t rxBytes = ccStatusRead(0x3B) & 0x7F;  // RXBYTES
  
  if (rxBytes == 0) {
    if (!digitalRead(PIN_GDO0)) {
      return;
    }
    rxBytes = ccStatusRead(0x3B) & 0x7F;
    if (rxBytes == 0) return;
  }
  
  // Overflow check
  if (rxBytes > 64) {
    ccStrobe(0x36);  // SIDLE
    ccStrobe(0x3A);  // SFRX
    ccStrobe(0x34);  // SRX
    return;
  }
  
  // Read frame
  uint8_t frame[256];
  memset(frame, 0, sizeof(frame));
  
  csLow();
  radioSPI.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
  ccXfer(0xFF);  // Burst read FIFO
  for (int i = 0; i < rxBytes; i++) {
    frame[i] = ccXfer(0);
  }
  radioSPI.endTransaction();
  csHigh();
  
  // RSSI and LQI
  int rssiRaw = ccRead(0x34);
  int lqi = ccRead(0x33) & 0x7F;
  int rssi = calculateRSSI(rssiRaw);
  
  totalFrames++;
  
  // Debug output
  Serial.print("RX[");
  Serial.print(rxBytes);
  Serial.print("]: ");
  for (int i = 0; i < rxBytes && i < 20; i++) {
    if (frame[i] < 16) Serial.print("0");
    Serial.print(frame[i], HEX);
    Serial.print(" ");
  }
  Serial.print(" RSSI:");
  Serial.println(rssi);
  
  // Parse header
  WMBusDevice dev;
  if (parseWMBusFrame(frame, rxBytes, dev)) {
    dev.rssi = rssi;
    dev.lqi = lqi;
    dev.lastSeen = millis();
    dev.lastHex = toHex(frame, rxBytes);
    dev.freqIndex = currentFreqIndex;
    
    // Update or add device
    if (devices.find(dev.id) != devices.end()) {
      devices[dev.id].rssi = rssi;
      devices[dev.id].lqi = lqi;
      devices[dev.id].lastSeen = millis();
      devices[dev.id].frameCount++;
      devices[dev.id].lastHex = dev.lastHex;
      devices[dev.id].freqIndex = currentFreqIndex;
    } else {
      dev.frameCount = 1;
      devices[dev.id] = dev;
      Serial.print(">>> NEW DEVICE: ");
      Serial.print(dev.id);
      Serial.print(" @ ");
      Serial.print(WMBUS_FREQUENCIES[currentFreqIndex].name);
      Serial.print(" (");
      Serial.print(dev.manufacturer);
      Serial.print(" - ");
      Serial.print(getDeviceTypeName(dev.deviceType));
      Serial.println(")");
    }
  }
  
  // Reset RX
  ccStrobe(0x36);  // SIDLE
  ccStrobe(0x3A);  // SFRX
  ccStrobe(0x34);  // SRX
}
