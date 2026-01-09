# wMBUS Multi-Frequency Scanner

ESP32-S3 + CC1101 based wireless M-Bus (wMBUS) scanner for 868 MHz band with web interface.

![License](https://img.shields.io/badge/license-MIT-blue.svg)
![Platform](https://img.shields.io/badge/platform-ESP32--S3-green.svg)
![PlatformIO](https://img.shields.io/badge/PlatformIO-ready-orange.svg)

## Features

- 📡 **Multi-Frequency Scanning** - Automatically scans 6 wMBUS frequencies:
  - 868.95 MHz (T1/C1 mode - main European frequency)
  - 868.30 MHz (S1 mode)
  - 868.25 MHz, 868.35 MHz, 868.50 MHz, 868.00 MHz
- 🔄 **Frequency Hopping** - 2 seconds dwell time per frequency
- 🌐 **Web Interface** - Real-time device list with auto-refresh
- 📊 **Device Detection** - Extracts unencrypted wMBUS header:
  - Device ID (serial number)
  - Manufacturer code (3-letter)
  - Device type (water, gas, heat, electricity, etc.)
  - RSSI signal strength
- 📱 **JSON API** - For integration with home automation
- 🔌 **Static IP** - Configurable network settings
- 📶 **AP Fallback** - Creates hotspot if WiFi fails

## Hardware

### Required Components
- ESP32-S3 development board
- CC1101 868 MHz radio module
- Antenna for 868 MHz

### Wiring

| CC1101 | ESP32-S3 |
|--------|----------|
| VCC    | 3.3V     |
| GND    | GND      |
| CS     | GPIO 10  |
| SCK    | GPIO 12  |
| MISO   | GPIO 13  |
| MOSI   | GPIO 11  |
| GDO0   | GPIO 5   |
| GDO2   | GPIO 6   |

## Installation

### Using PlatformIO (Recommended)

1. Clone this repository:
```bash
git clone https://github.com/YOUR_USERNAME/wmbus-scanner.git
cd wmbus-scanner
```

2. Edit `src/main.cpp` and set your WiFi credentials:
```cpp
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";
```

3. Adjust static IP if needed:
```cpp
IPAddress staticIP(192, 168, 1, 130);
IPAddress gateway(192, 168, 1, 1);
```

4. Build and upload:
```bash
pio run --target upload
```

5. Monitor serial output:
```bash
pio device monitor --baud 115200
```

### Using Arduino IDE

1. Copy `src/main.cpp` content to a new sketch
2. Select "ESP32-S3 Dev Module" board
3. Set WiFi credentials
4. Upload

## Usage

### Web Interface

Open `http://YOUR_IP_ADDRESS` in a browser to see:
- Current scanning frequency
- Number of discovered devices
- Total received frames
- Device list with details

### API Endpoints

| Endpoint | Description |
|----------|-------------|
| `GET /` | HTML dashboard |
| `GET /json` | JSON data of all devices |
| `GET /clear` | Clear device list |

### JSON Response Example

```json
{
  "devices": [
    {
      "id": 12345678,
      "manufacturer": "APT",
      "type": "Water",
      "typeCode": 7,
      "version": 5,
      "rssi": -65,
      "frameCount": 42,
      "lastSeen": 1234567890,
      "hex": "1944..."
    }
  ],
  "totalFrames": 1500,
  "uptime": 3600
}
```

## wMBUS Protocol

The scanner reads **unencrypted wMBUS frame headers**:

| Offset | Field | Description |
|--------|-------|-------------|
| 0 | Length | Frame length |
| 1 | C-field | Frame type |
| 2-3 | Manufacturer | 2 bytes, encoded |
| 4-7 | Device ID | 4 bytes, little-endian |
| 8 | Version | Device version |
| 9 | Device Type | Water=0x07, Gas=0x03, etc. |

**Note:** Payload data is typically AES-128 encrypted and requires the meter-specific key to decrypt.

## Device Types

| Code | Type |
|------|------|
| 0x02 | Electricity |
| 0x03 | Gas |
| 0x04 | Heat |
| 0x06 | Warm Water |
| 0x07 | Water |
| 0x08 | Heat Cost Allocator |

## Troubleshooting

### No devices found
- Check CC1101 wiring
- Verify antenna is connected
- Ensure you're in range of wMBUS devices (typically 100m)
- Most meters transmit only every few minutes

### WiFi connection fails
- Device creates AP "WMBUS-Scanner" (password: scanner123)
- Connect to AP and access http://192.168.4.1

### Serial garbage
- Set baud rate to 115200

## License

MIT License - feel free to use in your projects!

## Contributing

Pull requests welcome! Please open an issue first to discuss changes.

## Acknowledgments

- [CC1101 datasheet](https://www.ti.com/product/CC1101) by Texas Instruments
- wMBUS standard EN 13757
