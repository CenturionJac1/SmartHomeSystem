# SmartHomeSystem

A distributed smart home system developed for ECE 4710 at the University of Utah.

The system uses four ESP32-S3 development boards and communicates over a local Wi-Fi network using HTTP and UDP. It provides centralized control of a light fixture, a smart outlet, and a humidifier, together with soil moisture monitoring through an embedded web dashboard.

The system operates independently without an external router, internet connection, or cloud service.

## System Architecture

The final implementation consists of one central controller and three distributed device nodes.

```mermaid
flowchart TD
    Browser["Web Browser"]
    Central["Central Controller - ESP32-S3"]
    Light["Light Node - ID 1"]
    Outlet["Outlet Node - ID 2"]
    Humidifier["Humidifier Node - ID 3"]
    Soil["Soil Moisture Sensor"]
    PIR["PIR Motion Sensor"]
    LightRelay["Light Relay"]
    OutletRelay["Outlet Relay"]
    PZEM["PZEM-004T Power Monitor"]
    HumRelay["Active-LOW Relay"]
    Button["NOV-360 Power Button"]

    Browser <-->|HTTP| Central
    Central <-->|Wi-Fi / HTTP / UDP| Light
    Central <-->|Wi-Fi / HTTP / UDP| Outlet
    Central <-->|Wi-Fi / HTTP / UDP| Humidifier
    Soil -->|GPIO4 ADC| Central
    PIR -->|GPIO14| Light
    Light -->|GPIO5| LightRelay
    Outlet -->|GPIO6| OutletRelay
    Outlet <-->|UART GPIO17 and GPIO18| PZEM
    Humidifier -->|GPIO7| HumRelay
    HumRelay -->|Button Emulation| Button
```

The central controller provides the following services:

- Local Wi-Fi access point.
- Embedded web dashboard.
- UDP-based automatic device discovery.
- HTTP-based device control and status retrieval.
- Device availability monitoring.
- Local soil moisture acquisition.
- Aggregation of device status information.

Distributed nodes automatically connect to the central controller's Wi-Fi network, obtain network addresses dynamically, and reconnect following network interruptions.

## Quick Start

1. Ensure the humidifier is physically turned off before starting the system.
2. Power the central controller.
3. Power the three distributed device nodes.
4. Connect a phone or computer to the **SmartHomeSystem** Wi-Fi network.
5. Enter the Wi-Fi password defined in the firmware configuration.
6. Open **http://192.168.4.1** in a web browser.
7. Wait for the distributed devices to become available.
8. Control and monitor the devices through the dashboard.

The network does not provide internet access. If the connected device displays a no-internet warning, remain connected to the local network.

# Firmware

The firmware is implemented using ESP-IDF for the ESP32-S3 platform. Each subsystem handles its own sensor acquisition, device control, or communication responsibilities.

The central controller hosts the dashboard and manages communication with the distributed nodes.

## Firmware Modules

| Module | Function | Verification |
| --- | --- | --- |
| Central Controller | Wi-Fi AP, dashboard hosting, automatic discovery, HTTP communication, and device management. | Built, flashed, and tested. |
| Smart Lighting | Manual lighting control and automatic PIR-based operation. | Built and flashed; manual control demonstrated. |
| Smart Outlet | Relay control, timed shutoff, and power monitoring interface. | Firmware and dashboard integration implemented; live power measurements require further validation. |
| Humidifier | Active-low relay-based ON/OFF control with duplicate command prevention. | Physical ON/OFF operation demonstrated. |
| Soil Moisture Sensor | Local ADC sampling and relative moisture percentage calculation. | ADC sampling and dashboard integration demonstrated; calibration accuracy requires further validation. |

## GPIO Configuration

All pin numbers refer to ESP32-S3 GPIO numbers.

| Board | GPIO | Direction | Function |
| --- | --- | --- | --- |
| Central Controller | GPIO4 | Analog Input | Soil moisture sensor, ADC1 channel 3 |
| Smart Light | GPIO5 | Digital Output | Light relay control |
| Smart Light | GPIO14 | Digital Input | PIR motion detection |
| Smart Outlet | GPIO6 | Digital Output | Outlet relay control |
| Smart Outlet | GPIO17 | UART TX | Transmit to PZEM RX |
| Smart Outlet | GPIO18 | UART RX | Receive from PZEM TX |
| Humidifier | GPIO7 | Digital Output | Active-low relay control |

## Smart Lighting

The lighting firmware reads a PIR motion sensor and controls a relay output.

The dashboard supports three operating modes:

- **ON:** manually turn the light on.
- **OFF:** manually turn the light off.
- **AUTO:** automatically control the light based on motion detection.

In automatic mode, detected motion turns the light on and resets the inactivity timer. The light turns off after 10 seconds without motion.

| Setting | Value |
| --- | --- |
| Node ID | 1 |
| PIR sensor input | GPIO14 |
| Relay control output | GPIO5 |
| Inactivity timeout | 10 seconds |

The PIR sensor provides motion information to the lighting firmware, while the relay controls the connected lighting hardware.

## Soil Moisture Sensor

The soil moisture sensor is integrated directly into the central controller rather than operating as a separate wireless node.

This reduces the number of required ESP32-S3 boards and eliminates unnecessary network communication for local sensor acquisition.

| Setting | Value |
| --- | --- |
| Analog input | GPIO4 |
| ADC channel | ADC1 Channel 3 |
| ADC resolution | 12 bits |
| Samples per reading | 8 |
| Sampling interval | Approximately 2 seconds |
| Dry reference | 2661 |
| Wet reference | 2415 |

The firmware averages multiple ADC samples and converts the resulting raw value into a relative moisture percentage.

The conversion is calculated using:

```text
relative_percent = clamp(
    (2661 - raw) / (2661 - 2415) * 100,
    0,
    100
)
```

The dashboard displays both the raw ADC reading and the calculated relative moisture percentage.

The calibration references should be adjusted using representative dry and wet soil measurements. The reported percentage is a relative moisture indicator rather than an independently calibrated volumetric water-content measurement.

## Humidifier

The final implementation uses a HoMedics NOV-360 humidifier controlled by an active-low relay module.

The relay emulates presses of the humidifier's original power button. The humidifier retains its original internal control electronics and external USB power supply.

| Setting | Value |
| --- | --- |
| Node ID | 3 |
| Humidifier model | HoMedics NOV-360 |
| Control output | GPIO7 |
| Switching interface | Active-low relay |
| Idle GPIO level | HIGH |
| Active GPIO level | LOW |
| Button press duration | 500 ms |
| Release interval | 500 ms |

### Control Logic

The humidifier's original power button cycles through continuous mist, intermittent mist, and off states.

The firmware provides independent ON and OFF commands by generating different button-press sequences.

| Command | Operation |
| --- | --- |
| ON | One 500 ms button press |
| OFF | Two 500 ms button presses separated by a 500 ms release interval |
| Repeated ON | Ignored if the recorded state is already ON |
| Repeated OFF | Ignored if the recorded state is already OFF |

The final firmware configuration is:

```c
#define PRESS_LEVEL 0
#define REST_LEVEL 1

#define SHORT_PRESS_MS 500
#define RELEASE_MS 500
```

### ON Timing

```text
GPIO7

HIGH ─────┐         ┌────────────
          │         │
LOW       └─────────┘
             500 ms
```

### OFF Timing

```text
GPIO7

HIGH ─────┐         ┌─────────┐         ┌──────
          │         │         │         │
LOW       └─────────┘         └─────────┘
             500 ms   500 ms     500 ms
              Press   Release     Press
```

The relay is released when GPIO7 is HIGH and activated when GPIO7 is LOW.

The firmware serializes button operations and suppresses duplicate commands based on the last commanded state.

Physical ON and OFF operation was demonstrated using the final relay-based implementation.

### State Synchronization

The humidifier does not provide independent feedback indicating whether mist is physically being produced.

The dashboard therefore displays the last commanded mist state.

The humidifier must initially be in the OFF state before issuing the first ON command. Manual button operation, automatic shutoff, or power interruptions may cause the physical state to become inconsistent with the software state.

## Smart Outlet

The outlet node controls a relay output and executes its shutoff timer locally.

| Setting | Value |
| --- | --- |
| Node ID | 2 |
| Relay control output | GPIO6 |
| Relay control polarity | Active HIGH |
| Maximum timer duration | 3,600 seconds |
| Power monitoring interface | PZEM-004T |
| UART TX | GPIO17 |
| UART RX | GPIO18 |

The dashboard provides:

- Manual ON/OFF control.
- Commanded output state reporting.
- Configurable automatic shutoff timer.
- Timer cancellation.
- Electrical power monitoring interface.

The outlet timer executes locally on the device node. Once configured, timer execution does not depend on the browser remaining connected.

### Power Monitoring

The PZEM-004T power monitoring interface communicates with the ESP32-S3 through UART.

| Parameter | Configuration |
| --- | --- |
| UART peripheral | UART1 |
| Baud rate | 9600 |
| Data bits | 8 |
| Parity | None |
| Stop bits | 1 |
| Modbus address | 0xF8 |
| Function code | 0x04 |
| Input registers | 10 |
| Response validation | CRC16 |
| Response timeout | 500 ms |
| Polling delay | Approximately 2 seconds |

The firmware implements communication, response validation, measurement decoding, and dashboard integration for the following measurements:

| Measurement | Unit |
| --- | --- |
| Voltage | V |
| Current | A |
| Active power | W |
| Energy | kWh |
| Frequency | Hz |
| Power factor | Unitless |

Valid sensor measurements take priority when available.

Real-time electrical measurements have not been successfully validated on the final hardware. When measurements are unavailable and the outlet is on, the dashboard can display the connected fan's rated electrical specifications as fallback values.

| Rated specification | Value |
| --- | --- |
| Voltage | 120 V AC |
| Current | 0.6 A |
| Power | 72 W |
| Frequency | 60 Hz |

These values are equipment specifications, not measured electrical data.

Unavailable power measurements do not prevent normal outlet relay control.

# Central Controller and Dashboard Integration

The central controller provides a unified interface for the complete smart home system.

The dashboard is stored in:

```text
website/index.html
```

The HTML file is embedded into the central controller firmware during compilation.

The controller hosts the dashboard at:

```text
http://192.168.4.1
```

The browser communicates exclusively with the central controller. The controller manages communication with the distributed device nodes.

## Network Architecture

| Parameter | Configuration |
| --- | --- |
| Network type | Local Wi-Fi access point |
| Wi-Fi SSID | SmartHomeSystem |
| Controller IP address | 192.168.4.1 |
| Device addressing | Dynamic IP assignment |
| Device discovery | UDP |
| Device communication | HTTP |
| HTTP server port | 80 |
| Internet connection | Not required |

The distributed nodes are identified by their assigned node IDs rather than fixed IP addresses.

The central controller maintains device availability information and communicates with discovered nodes using their current network addresses.

## HTTP API

### Central Controller Endpoints

| Method | Endpoint | Description |
| --- | --- | --- |
| GET | `/` | Embedded web dashboard |
| GET | `/ping` | Controller reachability |
| GET | `/status` | Combined system status |
| POST | `/control` | Device control requests |

### Distributed Node Endpoints

| Method | Endpoint | Description |
| --- | --- | --- |
| GET | `/ping` | Node reachability |
| GET | `/status` | Device-specific status |
| POST | `/control` | Device-specific control |

The central controller forwards commands to the appropriate distributed node and aggregates device status for the dashboard.

The soil moisture sensor is handled locally by the central controller and does not require a separate wireless node.

### Testing Controller Connectivity

Connect to the SmartHomeSystem Wi-Fi network before running the following commands.

```bash
BASE=http://192.168.4.1

curl --fail "$BASE/ping"
curl --fail "$BASE/status"
```

Successful communication indicates that the controller is reachable. Device command acceptance does not independently verify physical relay operation or sensor accuracy.

## Robustness Features

The system implements several mechanisms to improve reliability:

- Automatic Wi-Fi reconnection.
- UDP-based device discovery.
- Dynamic device addressing.
- Device availability monitoring.
- HTTP request timeout handling.
- Independent distributed device operation.
- Local outlet timer execution.
- PZEM response and CRC validation.
- Humidifier command serialization.
- Duplicate humidifier command prevention.
- Soil moisture ADC sample averaging.

# Build and Flash

## Requirements

- Four ESP32-S3 development boards.
- ESP-IDF 6.x.
- USB data cables.
- Git.
- Compatible sensors and relay modules.
- A web browser.

The final firmware was developed and built using ESP-IDF v6.1.1.

Clone the repository:

```bash
git clone https://github.com/CenturionJac1/SmartHomeSystem.git

cd SmartHomeSystem
```

Activate the installed ESP-IDF environment before building.

On macOS, identify the connected serial port:

```bash
ls /dev/cu.*
```

Replace the example serial port in the following commands with the actual port of the connected ESP32-S3.

## Central Controller

Run the following commands from the repository root.

```bash
idf.py -B build-central-4board build
```

Flash and monitor:

```bash
idf.py -B build-central-4board \
  -p /dev/cu.usbmodem1101 flash monitor
```

The central controller uses the root CMake project and includes the local soil moisture sensor firmware.

The final controller configuration uses an 8 MB flash device and a 4 MB factory application partition.

## Distributed Device Nodes

The distributed-node project selects the appropriate firmware implementation using `DEVICE_NODE_ID`.

From the repository root:

```bash
cd firmware/distributed-node
```

### Smart Light

```bash
idf.py -B build-light \
  -D DEVICE_NODE_ID=1 build
```

```bash
idf.py -B build-light \
  -D DEVICE_NODE_ID=1 \
  -p /dev/cu.usbmodem1101 flash monitor
```

### Smart Outlet

```bash
idf.py -B build-outlet \
  -D DEVICE_NODE_ID=2 build
```

```bash
idf.py -B build-outlet \
  -D DEVICE_NODE_ID=2 \
  -p /dev/cu.usbmodem1101 flash monitor
```

### Humidifier

```bash
idf.py -B build-humidifier \
  -D DEVICE_NODE_ID=3 build
```

```bash
idf.py -B build-humidifier \
  -D DEVICE_NODE_ID=3 \
  -p /dev/cu.usbmodem1101 flash monitor
```

Exit the serial monitor using `Ctrl+]`.

Flash each board separately and verify its device identity and network connection in the startup log.

# Repository Structure

```text
SmartHomeSystem/
├── README.md
├── CMakeLists.txt
├── sdkconfig
├── partitions.csv
├── website/
│   └── index.html
└── firmware/
    ├── central-controller/
    │   ├── CMakeLists.txt
    │   ├── include/
    │   └── src/
    │       ├── main.c
    │       ├── Device_Manager.c
    │       ├── HTTP_Server.c
    │       ├── Node_Discovery.c
    │       └── Node_Client.c
    ├── distributed-node/
    │   ├── main/
    │   └── src/
    ├── smart-light/
    ├── smart-outlet/
    ├── humidifier/
    ├── moisture-sensor/
    └── shared/
```

The individual subsystem directories contain device-specific implementations used by the integrated firmware.

Changes to the dashboard require rebuilding and reflashing the central controller.

Generated build directories, temporary files, and local development artifacts should not be committed to the repository.

# System Verification

The final system was compiled and deployed to ESP32-S3 hardware during development and integration.

| Feature | Verification Status |
| --- | --- |
| Central controller Wi-Fi access point | Verified |
| Embedded web dashboard | Verified |
| Automatic device discovery | Verified |
| Wi-Fi reconnection | Observed during testing |
| HTTP device communication | Verified |
| Manual lighting control | Verified |
| PIR-based automatic lighting | Implemented; complete final hardware validation required |
| Outlet relay control | Implemented; complete final hardware validation required |
| Outlet automatic shutoff timer | Implemented; complete final hardware validation required |
| PZEM real-time measurements | Hardware validation incomplete |
| Humidifier ON/OFF control | Verified |
| Humidifier duplicate command prevention | Implemented |
| Soil moisture ADC sampling | Verified |
| Relative soil moisture display | Implemented; calibration validation required |

Extended simultaneous operation, repeated power-cycle testing, and complete validation of all operating modes are recommended.

# Known Limitations

- The humidifier does not provide independent physical mist-state feedback.
- Manual operation or automatic shutoff of the humidifier may cause state synchronization errors.
- Real-time PZEM electrical measurements have not been successfully validated on the final hardware.
- Rated fan specifications are not live electrical measurements.
- Soil moisture percentage depends on the accuracy of the calibration reference values.
- Remote operation is limited to the coverage area of the central controller's Wi-Fi access point.

# Electrical Safety

Use appropriately rated external power supplies, relay modules, and electrical connections.

Verify GPIO compatibility, relay trigger polarity, peripheral supply voltages, and UART interface levels before connecting hardware.

Mains-powered outlet wiring and PZEM connections must be inspected by qualified laboratory personnel before energizing the circuit.

Keep water and humidifier assemblies away from mains-powered circuitry.

Software timers, relay commands, and monitoring functions are not safety-rated protective devices.

# Troubleshooting

| Problem | Recommended Action |
| --- | --- |
| Serial port not found | Reconnect the USB cable and identify the current serial port. |
| Wi-Fi reports no internet | Remain connected to the SmartHomeSystem network. |
| Dashboard does not load | Check controller power and Wi-Fi connectivity. |
| Device is offline | Check node power and allow time for automatic reconnection. |
| Dashboard displays an older interface | Rebuild and reflash the central controller, then refresh the browser. |
| Humidifier does not respond | Verify relay polarity, GPIO7 connection, and the initial physical state. |
| Humidifier state is inconsistent | Return the humidifier to a known OFF state and restart the control sequence. |
| Power readings are unavailable | Inspect PZEM communication and have the electrical interface verified safely. |
| Soil moisture reading is inaccurate | Check the analog connection and recalibrate the dry and wet references. |

# Project Team

- **Taicheng Xu** — Software development, web dashboard, and project management.
- **Brandon Vo** — Communication protocols and central controller development.
- **Jacob Fowles** — Hardware design, assembly, and integration.
- **Minju Kim** — Device firmware development and system integration.

University of Utah — ECE 4710 Senior Capstone Project.

Final implementation: December 2026.