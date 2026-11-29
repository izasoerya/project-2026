## Program Description

This is program for Automatic Rain Recorder (ARR) to read tipping bucket using interrupt and expose the value over modbusRTU. This device expected to work with a modbus master device (`master-arr`).

Board: **ESP-12F (ESP8266, 4 MB)**. PlatformIO env: `brin-sulawesi-slave-arr`. Default slave id is `DEVICE_SLAVE_ID` (1), it can be changed over Modbus.

### Wiring

| Function             | Pin                | Note                                                |
| -------------------- | ------------------ | --------------------------------------------------- |
| Modbus RX (RS485 RO) | GPIO13 (D7)        | UART0 swapped                                       |
| Modbus TX (RS485 DI) | GPIO15 (D8)        | UART0 swapped, needs its 10k boot pull-down to GND  |
| Tipping bucket       | GPIO4 (D2) → GND   | reed switch, internal pull-up, counts falling edges |
| Log output           | GPIO2 (D4), 115200 | UART1 TX only, use a separate USB-serial adapter    |

The USB UART (GPIO1/3) is silent after boot: UART0 is the Modbus bus, so nothing
but Modbus frames is ever sent on it. The RS485 module must switch direction by
itself (no DE/RE pin is driven).

### Device Feature

1. Record rain tips in daily, half day, and hourly windows (local time WITA, reset at 00:00 / 12:00 / top of hour)
2. Log system data (rssi, free heap, min free heap, largest block, reset reason)
3. Store the tip counts in flash (LittleFS) in case of crash or reboot (at most every 10 s, and right before a restart)
4. Fallback to uptime windows for the tip reset while the clock is not set
5. Every minute over MQTT: send the system log, check OTA, ping and reset. Modbus keeps being served while WiFi connects and while listening
6. Timeout (20 s) when connecting WiFi, that minute is skipped and retried next minute
7. Software watchdog of 60 s (on top of the ESP8266 built-in ~3 s / ~8 s watchdogs)

### Server Feature

The rain data goes to the master over Modbus. The slave sends its own system log
to the server over MQTT (user `device_node_arr_2`, topics `devices/Node-ARR-2/...`). Server
details are in `docs/Node-ARR-2-jalur-telemetri.md`.

Every minute: WiFi → MQTT → listen 5 s to `/ota` `/ping` `/cmd` → publish `/data` → WiFi off.

1. Ping this device (`/ping` → `/pong`)
2. OTA over MQTT (`/ota` → `/ota/status`), same protocol as master-arr
3. `/cmd` type `reset`: acked on `/cmd/ack`, then restart. Any other type is acked `success:false`
4. Ignore empty (retained-clear) or invalid messages
5. A repeated (retained) `commandId` / OTA `jobId` is not executed twice, the stored ack / report is resent

The ESP8266 heap can't hold two TLS sessions, so MQTT is closed after the
`received` state and before the download. The final report is stored and sent on
the next connect: right after the restart on success, or at the next check
(1 minute) on failure.

`/data` CSV columns, in this order (docs section 2):

| Col | Key                  | Value                         |
| --- | -------------------- | ----------------------------- |
| 1   | `latitude`           | `SLAVE_ARR_LATITUDE` (fixed)  |
| 2   | `longitude`          | `SLAVE_ARR_LONGITUDE` (fixed) |
| 3   | `rssi`               | dBm                           |
| 4   | `free_heap`          | bytes                         |
| 5   | `min_free_heap`      | bytes, lowest since boot      |
| 6   | `largest_block_heap` | bytes                         |

For a station without the location sensors set `CSV_WITH_LOCATION = false`
(columns 3-6 only).

### Modbus Slave Feature

1. Expose rain tips daily, half day, hourly
2. Expose system data (rssi, free heap, min free heap, largest block, reset reason)
3. R/W register for clock sync
4. R/W for baud and slave id control (saved in flash)
5. W for restart MCU

Holding registers (FC03 read, FC06 / FC16 write), 32-bit values are high word first:

| Reg   | Access | Content                                             |
| ----- | ------ | --------------------------------------------------- |
| 0     | r      | tips since 00:00 (or current 24 h uptime window)    |
| 1     | r      | tips since 00:00 / 12:00 (or current 12 h window)   |
| 2     | r      | tips since top of hour (or current 1 h window)      |
| 3-4   | rw     | unix time UTC (uint32), 0 = clock not set           |
| 5     | r      | rssi dBm (int16) of the last OTA check, 0 = no WiFi |
| 6-7   | r      | free heap (uint32)                                  |
| 8-9   | r      | min free heap since boot (uint32)                   |
| 10-11 | r      | largest free block (uint32)                         |
| 12    | r      | reset reason, see below                             |
| 13    | rw     | slave id (1..247)                                   |
| 14    | rw     | baud code: 0 = 4800, 1 = 9600, 2 = 19200            |
| 15    | rw     | write 1 to restart, reads 0                         |

Invalid writes (unix time before 2024, id out of range, unknown baud code) are reverted.

Reset reason (ESP8266 `rst_info.reason`): 0 power on, 1 hardware WDT, 2 exception,
3 software WDT, 4 software restart (Modbus restart, OTA, 60 s watchdog), 5 deep
sleep wake, 6 external reset.

### Code layout

| Path                         | Content                                                    |
| ---------------------------- | ---------------------------------------------------------- |
| `main.cpp`                   | setup / loop, Modbus service, tip ISR, window reset, saves |
| `consts/global_config.h`     | wiring, WiFi, MQTT placeholders, timings, Modbus defaults  |
| `models/task_context.h`      | register map, sensor / modbus / network contexts           |
| `models/datastore.h`         | register image, `/data` CSV                                |
| `services/application.h`     | minute check: WiFi, MQTT, outbox, deferred OTA, /data      |
| `services/mqtt_client.h`     | MQTT over secure WebSocket for the ESP8266                 |
| `services/mqtt_cmd_parser.h` | `/cmd`, `/ota` and `/ping` handling                        |
| `services/db.h`              | LittleFS storage                                           |
| `utils/watchdog.h`           | 60 s software watchdog                                     |
| `utils/sys_info.h`           | heap, min heap, reset reason                               |
