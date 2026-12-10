# SmartHomeSystem

A modular smart home system developed for ECE 4710. Five ESP32-S3 boards run the system. One central controller hosts the web dashboard and communicates over local Wi-Fi with four device nodes for lighting, a smart outlet with power monitoring, two humidifier channels, and soil moisture. Users connect directly to the controller over Wi-Fi and operate the system through a browser without an internet connection or external router.

## Quick Start

1. Power the central controller, then power the four device nodes.
2. Connect your phone or computer to the Wi-Fi network **SmartHomeSystem**.
3. Use the Wi-Fi credentials in `firmware/shared/Network_Config.h`.
4. Open **[http://192.168.4.1](http://192.168.4.1)** in a browser.
5. Wait for **Controller connected** and use the device cards.

If your phone reports that the network has no internet access, choose to remain connected. Control is available within range of the controller's access point.

## System Architecture

![SmartHomeSystem architecture showing the web dashboard, central controller, and four wireless device nodes](docs/system-architecture.webp)

The controller checks the nodes at their configured addresses and reports availability through the dashboard. The humidifier relay symbol in the diagram represents the switching function. The firmware sends momentary button presses through two GPIO outputs, one per humidifier channel.

| Board | ESP-IDF project | IPv4 address | Peripheral signals |
| --- | --- | --- | --- |
| Central Controller | `firmware/central-controller` | `192.168.4.1` | Wi-Fi access point and dashboard |
| Smart Light | `firmware/smart-light` | `192.168.4.10` | Relay IN → GPIO5, PIR OUT → GPIO14 |
| Smart Outlet | `firmware/smart-outlet` | `192.168.4.11` | Relay IN → GPIO6, optional PZEM UART TX GPIO17 and RX GPIO18 |
| Humidifier | `firmware/humidifier` | `192.168.4.12` | Button-press outputs on GPIO7 and GPIO8 |
| Plant Sensor | `firmware/moisture-sensor` | `192.168.4.13` | Analog output → GPIO4 (ADC1 channel 3) |

Keep `firmware/shared/` alongside the projects. It contains the Wi-Fi configuration and shared node networking code. The nodes use fixed addresses and reconnect after interruptions. The controller assigns addresses to phones and computers via DHCP.

## Web Dashboard User Guide

### 1. Home overview

The controller serves its embedded dashboard at `/`. The page requests combined device status from `/status` and sends commands to `/control`. Node availability reflects the controller’s ability to reach the corresponding firmware. Physical relay contacts and mist output require separate hardware verification.

### 2. Smart Light

- **OFF:** manually turn the light off.
- **ON:** manually turn the light on.
- **AUTO:** enable motion-based control. PIR motion turns the light on and resets the inactivity timer; the light turns off after 10 seconds without motion.
- The PIR panel displays motion detected, no motion, unknown, or sensor error as appropriate.

### 3. Smart Outlet

Use the ON/OFF controls to command the outlet relay. The displayed output state represents the commanded state, not independent confirmation of relay contacts.

**Auto-off Timer:** turn the outlet on, enter a positive whole-number duration, select Seconds, Minutes, or Hours, and press **Set Timer**. The maximum duration is 3,600 seconds (one hour). The outlet node performs the shutoff locally, even if the browser disconnects. Canceling the timer leaves the current outlet power state unchanged; manually turning the outlet off clears the timer.

**Power Monitoring:** the PZEM-004T V4.0 is part of the outlet, not a separate dashboard card.

| Reading | Unit |
| --- | --- |
| Current Power (active power) | W |
| Voltage | V |
| Current | A |
| Energy (cumulative meter reading) | kWh |
| Frequency | Hz |
| Power Factor | Unitless |

The outlet reports measurements when the meter returns valid data. A reported power alarm is informational.

### 4. Humidifiers

Each humidifier has its own **Toggle Mist** button. Pressing it requests a momentary simulated press of the physical MIST button. The firmware drives the corresponding GPIO high for 250 ms and then low, followed by a 350 ms recovery interval. Each humidifier has an independent task and busy state.

The actual mist state is not independently measured. The dashboard may show Unknown even when the humidifier is operating. Wait until the control is ready before pressing again. The live interface does not provide independent ambient-light control.

### 5. Plant Sensor

The Plant Sensor reports raw ADC and a relative moisture percentage. The percentage depends on the dry and wet reference readings.

## Hardware and GPIO Configuration

All pin numbers refer to ESP32-S3 GPIO numbers.

| Subsystem | GPIO | Purpose |
| --- | --- | --- |
| Plant Sensor | 4 | ADC1 channel 3, analog input |
| Smart Light | 5 | Relay control output |
| Smart Outlet | 6 | Relay control output |
| Humidifier 1 | 7 | Active-high button pulse |
| Humidifier 2 | 8 | Active-high button pulse |
| PIR | 14 | Motion input |
| PZEM | 17 | ESP32 UART TX |
| PZEM | 18 | ESP32 UART RX |

### Lighting and outlet

Lighting uses GPIO 5 and PIR GPIO 14, with a 10-second inactivity timeout. Outlet control uses GPIO 6, active high, and supports a local shutoff timer. Relay polarity and wiring must match the actual hardware. Test control logic with a suitable low-voltage load before any mains-powered test.

### PZEM power monitoring

The driver uses UART1, 9600 baud, 8N1, Modbus RTU address `0xF8`, function `0x04`, and ten input registers. It checks response length, header and CRC16, and polls in a background task with a 500 ms response timeout and a 2-second delay between attempts. Invalid readings do not prevent outlet relay control. The register mapping is a candidate implementation pending confirmation against the actual V4.0 hardware and manual.

### Humidifier button control

GPIO 7 and GPIO 8 are independent digital outputs intended for 2N2222-based button emulation. The proposed active-high drive requires a verified compatible low-side button circuit, appropriate base resistor and pull-down, and correct transistor pinout. Do not connect the old servo mechanism to these outputs expecting PWM. Actual button polarity and pulse timing require hardware verification.

### Soil moisture calibration

The firmware averages eight ADC samples and updates approximately every two seconds. Current reference readings are 2661 (air/dry reference) and 2415 (water/wet reference).

```text
relative_percent = clamp((2661 - raw) / (2661 - 2415) * 100, 0, 100)
```

Update `dry_raw` and `wet_raw` in `firmware/central-controller/src/Device_Manager.c` after measuring representative dry and wet soil. A floating or disconnected analog input can produce plausible readings; software validity alone does not establish sensor connection.

### Electrical safety

Use appropriately rated external power supplies for peripherals; the ESP32 is a controller, not a power supply for all loads. Verify UART logic levels and electrical isolation before connecting the PZEM or a USB-connected computer. Mains wiring, grounding, insulation, strain relief, and enclosure must be checked by qualified laboratory personnel before energizing the outlet. Keep water and humidifier assemblies away from mains circuitry. Do not treat the software timer or alarm as a safety-rated protective device.

## Build and Flash

Use an ESP-IDF 6.x environment, five ESP32-S3 boards, and a USB data cable. The controller's first build may need internet access to fetch cJSON. Connect each board by USB and flash its matching project separately. For example, from the repository root on macOS:

```bash
cd firmware/central-controller
ls /dev/cu.*
idf.py set-target esp32s3
idf.py -p /dev/cu.usbserial-10 build flash monitor
```

Replace the example port with the detected port. Exit the serial monitor with `Ctrl+]`. Repeat these commands from each node's project directory. Use each node's serial log to check its Wi-Fi connection and IPv4 address.

## HTTP API

All live dashboard requests use the same origin as the embedded page.

| Method | Path | Description |
| --- | --- | --- |
| GET | `/` | Embedded dashboard |
| GET | `/ping` | Controller reachability |
| GET | `/status` | Combined device status |
| POST | `/control` | Device command, form-encoded body |

### Control commands

| Device ID | Action | Value |
| --- | --- | --- |
| `light_01` | `mode` | `off`, `on`, `auto` |
| `outlet_01` | `power` | `off`, `on` |
| `outlet_01` | `timer` | Integer seconds, 1–3600 |
| `outlet_01` | `cancel_timer` | Omit |
| `humidifier_01` | `toggle_mist` | Omit |
| `humidifier_02` | `toggle_mist` | Omit |
| `plant_01` | — | Read-only |

Example requests (connect to the ESP32 Wi-Fi first; control requests operate real hardware):

```bash
BASE=http://192.168.4.1
curl --fail "$BASE/ping"
curl --fail "$BASE/status"
curl --fail -d 'device=light_01&action=mode&value=auto' "$BASE/control"
# With a safe, verified test load only:
curl --fail -d 'device=outlet_01&action=power&value=on' "$BASE/control"
curl --fail -d 'device=outlet_01&action=timer&value=10' "$BASE/control"
curl --fail -d 'device=outlet_01&action=cancel_timer' "$BASE/control"
curl --fail -d 'device=outlet_01&action=power&value=off' "$BASE/control"
# With verified humidifier button hardware only:
curl --fail -d 'device=humidifier_02&action=toggle_mist' "$BASE/control"
```

Accepted commands return `{"success":true}`. Invalid commands return HTTP 400, unavailable or busy devices return HTTP 409, and internal command failures return HTTP 500. Acceptance of a button command does not confirm physical mist operation.

### Example status response

Illustrative response with PZEM data unavailable (not a recorded measurement):

```json
{
  "light": {"available": true, "state": 0, "motion": false, "sensor_error": false},
  "outlet": {
    "available": true, "on": false, "remaining_seconds": 0,
    "power_valid": false, "voltage": null, "current": null,
    "watts": null, "energy_kwh": null, "frequency": null,
    "power_factor": null, "alarm": null
  },
  "humidifier": {"available": true, "busy": false, "mist_state_known": false, "mist_on": null},
  "humidifier2": {"available": true, "busy": false, "mist_state_known": false, "mist_on": null},
  "soil": {"valid": true, "raw": 2541, "calibrated": true, "percent": 48.8}
}
```

Light state codes: `0` automatic off, `1` automatic on, `2` manual on, `3` manual off, `4` error. Unknown measurements use JSON `null`. The outlet's `power_valid` field indicates whether the latest measurement transaction succeeded.

## Repository Layout

```text
SmartHomeSystem/
├── README.md
├── docs/system-architecture.webp
└── firmware/
│   ├── central-controller/
│   │   ├── CMakeLists.txt
│   │   ├── include/Device_Manager.h
│   │   └── src/
│   │       ├── main.c
│   │       ├── Device_Manager.c
│   │       ├── HTTP_Server.c
│   │       └── index.html
│   ├── smart-light/
│   ├── smart-outlet/
│   │   ├── include/Power_Sensor.h
│   │   └── src/
│   │       ├── main.c
│   │       └── Power_Sensor.c
│   ├── humidifier/
│   ├── moisture-sensor/
│   └── shared/
```

Selected files are shown. Editing the HTML requires rebuilding and reflashing the firmware to update the ESP32-hosted page. Keep generated build directories out of source commits.

## Troubleshooting

| Symptom | Action |
| --- | --- |
| Serial port does not exist | Reconnect the USB cable, list ports again, and update `-p`. |
| Wi-Fi says no internet | Remain connected to the controller network; internet is not required. |
| Dashboard does not open | Check controller power, Wi-Fi connection and `http://192.168.4.1/ping`. |
| Old dashboard appears | Confirm the latest firmware was flashed and reload the page. |
| Power readings show dashes | PZEM data is unavailable; check logs and have the interface verified safely. |
| Mist status is Unknown | Expected: the system has no independent mist-state feedback. |
| Humidifier control is busy | Wait for the current button pulse and recovery interval to finish. |
| Soil percentage looks inaccurate | Check raw ADC and recalibrate using representative soil. |

## Verification

The 5-board release notes record successful builds of all five ESP32-S3 projects with ESP-IDF v6.0 and host-side checks of controller routing, status decoding, offline nodes, moisture display, and a light command. Physical flashing and the full five-board demo remain unverified for this release.

- [ ] Verify all four nodes appear online and recover after power cycling.
- [ ] Verify manual and automatic light modes using the PIR sensor.
- [ ] Verify outlet switching, timer expiration and cancellation, and PZEM readings with lab-approved test hardware.
- [ ] Verify both humidifier channels and calibrate moisture readings with representative soil.
