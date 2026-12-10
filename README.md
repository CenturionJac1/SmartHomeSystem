# SmartHomeSystem

An ECE 4710 smart home system running on five ESP32-S3 boards. The central controller creates the `SmartHomeSystem` Wi-Fi network, serves a web dashboard, and exchanges HTTP requests with four device nodes. A phone or computer can monitor and control the system within Wi-Fi range without an external router or internet connection.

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

## Build and Flash

Use an ESP-IDF 6.x environment, five ESP32-S3 boards, and a USB data cable. The controller's first build may need internet access to fetch cJSON. Connect each board by USB and flash its matching project separately. For example, from the repository root on macOS:

```bash
cd firmware/central-controller
ls /dev/cu.*
idf.py set-target esp32s3
idf.py -p /dev/cu.usbserial-10 build flash monitor
```

Replace the example port with the detected port. Exit the serial monitor with `Ctrl+]`. Repeat these commands from each node's project directory. Use each node's serial log to check its Wi-Fi connection and IPv4 address.

## Open the Dashboard

1. Power the central controller, then power the four node boards.
2. Connect a phone or computer to **SmartHomeSystem**. The development Wi-Fi password is in `firmware/shared/Network_Config.h`.
3. If the device reports no internet access, stay connected and open the [dashboard](http://192.168.4.1/).

The controller embeds `firmware/central-controller/src/index.html`. Rebuild and flash the controller after changing the dashboard HTML.

## Device Controls

| Device | Dashboard behavior |
| --- | --- |
| Smart Light | Select **ON**, **OFF**, or **AUTO**. In Auto mode, PIR motion turns the light on and resets a 10-second inactivity timer. |
| Smart Outlet | Switch the relay on or off and set or cancel an auto-off timer of up to 3,600 seconds. The outlet node runs the timer locally. |
| Outlet Power Sensor | A compatible PZEM meter provides voltage, current, active power, energy, frequency, and power factor. Readings are unavailable until the node receives valid meter data. |
| Humidifiers | Each channel sends a 250 ms button pulse followed by a 350 ms recovery interval. The dashboard reports the physical mist state as unknown because the system has no mist feedback. |
| Plant Sensor | The sensor node reports raw ADC data. The controller converts it to a relative moisture percentage using dry and wet references of 2661 and 2415. Adjust those values in `firmware/central-controller/src/Device_Manager.c` after calibration. |

## HTTP API

| Method | Controller route | Purpose |
| --- | --- | --- |
| GET | `/` | Embedded dashboard |
| GET | `/ping` | Controller reachability |
| GET | `/status` | Combined node status |
| POST | `/control` | Form-encoded device command |

| Device ID | Action | Value |
| --- | --- | --- |
| `light_01` | `mode` | `off`, `on`, `auto` |
| `outlet_01` | `power` | `off`, `on` |
| `outlet_01` | `timer` | Integer seconds from 1 to 3,600 |
| `outlet_01` | `cancel_timer` | Omit |
| `humidifier_01`, `humidifier_02` | `toggle_mist` | Omit |

```bash
curl --fail --max-time 5 http://192.168.4.1/ping
curl --fail --max-time 5 http://192.168.4.1/status
curl --fail --max-time 5 http://192.168.4.13/moisture
```

## Verification

The 5-board release notes record successful builds of all five ESP32-S3 projects with ESP-IDF v6.0 and host-side checks of controller routing, status decoding, offline nodes, moisture display, and a light command. Physical flashing and the full five-board demo remain unverified for this release.

- [ ] Verify all four nodes appear online and recover after power cycling.
- [ ] Verify manual and automatic light modes using the PIR sensor.
- [ ] Verify outlet switching, timer expiration and cancellation, and PZEM readings with lab-approved test hardware.
- [ ] Verify both humidifier channels and calibrate moisture readings with representative soil.
