## Program Description

This is program for Automatic Rain Recorder (ARR) to read tipping bucket using interrupt and expose the value over modbusRTU. This device expected to work with a modbus master device (`master-arr`).

Modbus-only port of `slave-arr` to the **ESP32-C3 SuperMini** (same board as `master-arr`): same register map, **no WiFi / MQTT / OTA**. PlatformIO env: `brin-sulawesi-slave-arr-supermini`. Default slave id is `DEVICE_SLAVE_ID` (1), it can be changed over Modbus.

### Wiring

| Function             | Pin           | Note                                                |
| -------------------- | ------------- | --------------------------------------------------- |
| Modbus RX (RS485 RO) | GPIO1         | hardware UART1 (`Serial1`)                          |
| Modbus TX (RS485 DI) | GPIO0         | hardware UART1 (`Serial1`)                          |
| Tipping bucket       | GPIO5 → GND   | reed switch, internal pull-up, counts falling edges |
| Status LED           | GPIO8         | onboard LED, toggles every second                   |
| Log output           | USB-C, 115200 | native USB CDC (`Serial`)                           |

Logs and the Modbus bus are on separate peripherals, so nothing but Modbus frames is
ever sent on the bus. Logs are dropped (not blocking) when no USB host is connected.
The RS485 module must switch direction by itself (no DE/RE pin is driven).

### Device Feature

1. Record rain tips in daily, half day, and hourly windows (local time WITA, reset at 00:00 / 12:00 / top of hour)
2. Log system data (free heap, min free heap, largest block, reset reason)
3. Store the tip counts in NVS in case of crash or reboot (at most every 10 s, and right before a restart)
4. Fallback to uptime windows for the tip reset while the clock is not set
5. Task watchdog of 60 s on the loop task (same as master-arr)

The WiFi radio is never started. Firmware updates are by USB only.

### Modbus Slave Feature

1. Expose rain tips daily, half day, hourly
2. Expose system data (free heap, min free heap, largest block, reset reason)
3. R/W register for clock sync
4. R/W for baud and slave id control (saved in NVS)
5. W for restart MCU

Holding registers (FC03 read, FC06 / FC16 write), 32-bit values are high word first:

| Reg   | Access | Content                                             |
| ----- | ------ | --------------------------------------------------- |
| 0     | r      | tips since 00:00 (or current 24 h uptime window)    |
| 1     | r      | tips since 00:00 / 12:00 (or current 12 h window)   |
| 2     | r      | tips since top of hour (or current 1 h window)      |
| 3-4   | rw     | unix time UTC (uint32), 0 = clock not set           |
| 5     | r      | rssi, always 0 (no WiFi, kept to match slave-arr)   |
| 6-7   | r      | free heap (uint32)                                  |
| 8-9   | r      | min free heap since boot (uint32)                   |
| 10-11 | r      | largest free block (uint32)                         |
| 12    | r      | reset reason, see below                             |
| 13    | rw     | slave id (1..247)                                   |
| 14    | rw     | baud code: 0 = 4800, 1 = 9600, 2 = 19200            |
| 15    | rw     | write 1 to restart, reads 0                         |

Invalid writes (unix time before 2024, id out of range, unknown baud code) are reverted.

Reset reason (ESP32 `esp_reset_reason_t`, **different codes from slave-arr**): 1 power on,
2 external pin, 3 software restart (Modbus restart), 4 panic, 5 interrupt WDT,
6 task WDT (60 s watchdog), 7 other WDT, 8 deep sleep wake, 9 brownout.

### Code layout

| Path                     | Content                                                           |
| ------------------------ | ----------------------------------------------------------------- |
| `main.cpp`               | setup / loop, Modbus service, tip ISR, window reset, saves, LED   |
| `consts/global_config.h` | wiring, timings, Modbus defaults                                  |
| `models/task_context.h`  | register map, sensor / modbus contexts                            |
| `models/datastore.h`     | register image                                                    |
| `services/db.h`          | NVS (Preferences) storage                                         |
| `utils/watchdog.h`       | 60 s task watchdog                                                |
| `utils/sys_info.h`       | heap, min heap, reset reason                                      |
