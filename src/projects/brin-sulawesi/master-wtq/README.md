## Master Program WTQ (Water Quality)

This program is the master of a water quality station. It reads a turbidity
slave (`slave-turbidity`) and an AWLR water-level sensor over Modbus RTU, and the
accu and solar panel voltages over INA226. It pushes the data to the server over
MQTT and takes commands from it (two-way communication).

PlatformIO env: `brin-sulawesi-wtq`. The station is selected with `DEVICE_ID`
(1..9) in `consts/global_config.h`; only device 1 is filled in, devices 2..9 are
placeholders that stop the build until they are configured.

### MQTT Feature

1. Push averaged sensor data and system log to `/data` (QoS 1)
2. Ping this device (`/ping` → `/pong`)
3. OTA over MQTT (`/ota` → `/ota/status`)
4. Calibration mode, streams raw data to `/stream` (up to 15 min)
5. Set the publish interval, battery profile and turbidity calibration from the dashboard
6. Publish timeout (15 s) for each window, retry with backoff while it lasts
7. Ignore empty (retained-clear), invalid or repeated MQTT messages
8. Every command with a `commandId` is acked on `/cmd/ack`

### Modbus RTU Feature

Bus: `Serial1` 9600 8N1, RX 20 / TX 21.

| Device          | Slave ID           | Register | Use                                     |
| --------------- | ------------------ | -------- | --------------------------------------- |
| AWLR            | `DEVICE_ID` (1..9) | `0x100`  | water level (read)                      |
| slave-turbidity | `DEVICE_ID + 10`   | 1        | NTU × 10, DFRobot formula (read, int16) |
| slave-turbidity | `DEVICE_ID + 10`   | 4, 5     | calibration m × 1000, c × 10 (write)    |
| slave-turbidity | `DEVICE_ID + 10`   | 8        | restart slave (write 1)                 |

The turbidity slave supports FC03 and FC06 only, so every write is a single
register write. Its full register map is in `slave-turbidity/docs/modbus-registers.md`.

> The turbidity slave ships with ID **1**, the same ID as the AWLR on the same
> bus. Set its register 9 to `DEVICE_ID + 10` (11 for WTQ-1) before installing.

### Device Feature

1. Sample every `DELAY_SAMPLING` (10 s on WTQ-1), average every publish interval
   (default `DELAY_TX`, 60 s on WTQ-1). Only valid readings are averaged.
2. WiFi is off between publish windows to save power
3. Log system data (rssi, free heap, min free heap, largest block)
4. Battery profile: below `bottom` V the publish is skipped to save power.
   A failed INA reading never suspends the station.
5. Restart if WiFi can't connect within 20 s
6. Task WDT of 60 s
7. Settings (interval, profile, last command / OTA job) are kept in NVS

### Data contract (must match the dashboard)

`/data` and `/stream` CSV columns, in this order. Register the sensors on the
dashboard in the same order (see `docs/wtq-1.md` section 2):

| Col | Key                  | Value                                     |
| --- | -------------------- | ----------------------------------------- |
| 1   | `latitude`           | `WTQ_LATITUDE` (fixed, per DEVICE_ID)     |
| 2   | `longitude`          | `WTQ_LONGITUDE` (fixed, per DEVICE_ID)    |
| 3   | `turbidity`          | NTU × 10 (turbidity reg 1, avg of window) |
| 4   | `tinggi_muka_air`    | AWLR raw reading (avg of window)          |
| 5   | `v_accu`             | accu voltage (avg of window)              |
| 6   | `v_panel`            | solar/input voltage (avg of window)       |
| 7   | `profile`            | always `1`                                |
| 8   | `rssi`               | dBm                                       |
| 9   | `free_heap`          | bytes                                     |
| 10  | `min_free_heap`      | bytes                                     |
| 11  | `largest_block_heap` | bytes                                     |

Negative values are error codes: a Modbus error (e.g. `-226` no response) or
`-999` turbidity sensor fault. `-226` on a voltage means the INA226 did not respond.
Turbidity is sent unscaled, so the dashboard formula must divide it by 10.

### `/cmd` types

Payload: `{"commandId":"…","payload":{"type":"…", …}}`.

| `type`                      | Fields                                              | Effect                                           |
| --------------------------- | --------------------------------------------------- | ------------------------------------------------ |
| `set_interval`              | `intervalSeconds` (10..1800)                        | publish interval, applied after the next publish |
| `reset`                     |                                                     | ack, then restart the master                     |
| `restart_slave`             |                                                     | restart the turbidity slave (reg 8)              |
| `set_turbidity_calibration` | `m`, `c`                                            | write slave regs 4-5, saved in its EEPROM        |
| `sync_time`                 |                                                     | acked `success:false`, WTQ has no slave clock    |
| `get_status`                |                                                     | firmware version, uptime, interval, reset reason |
| `set_profile`               | `bottom`, `top` (V)                                 | battery danger / warning thresholds              |
| `calibrate`                 | `sensorKey`: `turbidity`, `tinggi_muka_air` or null | stream to `/stream` every 3 s, up to 15 min      |
| `done-calibrate`            |                                                     | leave calibration mode                           |

Repeated (retained) `commandId` and OTA `jobId` are not executed twice; the
stored ack / report is resent instead.

> `set_turbidity_calibration` changes the slave's calibrated value (reg 2), but
> the master reads reg 1 (DFRobot formula). Change the address of `turb_list` in
> `consts/sensors.h` to 2 if the slave calibration should be used.

### Code layout

| Path                         | Content                                            |
| ---------------------------- | -------------------------------------------------- |
| `main.cpp`                   | WDT, sensor selection by `DEVICE_ID`, kernel start |
| `consts/global_config.h`     | per-device config, topics, timings                 |
| `consts/sensors.h`           | Modbus and INA226 sensor lists                     |
| `consts/slave_registers.h`   | turbidity slave register map                       |
| `services/fsm_kernel.h`      | sample → average → publish loop, calibration mode  |
| `services/application.h`     | WiFi/MQTT connect, outbox, deferred OTA, sampling  |
| `services/mqtt_cmd_parser.h` | `/cmd`, `/ota`, `/ping` handling                   |
| `services/slave_client.h`    | Modbus writes to the turbidity slave               |
| `services/db.h`              | NVS storage                                        |
| `models/datastore.h`         | sensor object and CSV payload                      |
