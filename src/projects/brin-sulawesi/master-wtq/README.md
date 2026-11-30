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
| AWLR            | 1                  | `0x100`  | water level (read)                      |
| slave-turbidity | 2                  | 1        | NTU × 10, DFRobot formula (read, int16) |
| slave-turbidity | 2                  | 4, 5     | calibration m × 1000, c × 10 (write)    |
| slave-turbidity | 2                  | 8        | restart slave (write 1)                 |

The turbidity slave supports FC03 and FC06 only, so every write is a single
register write. Its full register map is in `slave-turbidity/docs/modbus-registers.md`.

> The turbidity slave ships with ID **1**, the same ID as the AWLR on the same
> bus. Set its register 9 to **2** before installing.

### Device Feature

1. Sample every `DELAY_SAMPLING` (10 s on WTQ-1), publish 3 rows (bottom, average, top) every publish interval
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
| 1   | `turbidity`          | NTU × 10 (turbidity reg 1)                |
| 2   | `tinggi_muka_air`    | AWLR raw reading                          |
| 3   | `v_accu`             | accu voltage                              |
| 4   | `v_panel`            | solar/input voltage                       |
| 5   | `profile`            | always `1`                                |
| 6   | `rssi`               | dBm                                       |
| 7   | `free_heap`          | bytes                                     |
| 8   | `min_free_heap`      | bytes                                     |
| 9   | `largest_block_heap` | bytes                                     |
| 10  | `status_turbidity`   | turbidity slave status                    |
| 11  | `status_awlr`        | AWLR status                               |
| 12  | `status_ina`         | INA226 status (accu, then solar)          |

Status columns: `1` = sensor working, negative = error code:

| Code   | Meaning                                                      |
| ------ | ------------------------------------------------------------ |
| `-226` | Modbus slave did not respond, or INA226 begin / I2C failed   |
| `-999` | turbidity slave reports a sensor fault                       |
| `-N`   | other Modbus error N (e.g. `-2` illegal data address)        |

Modbus status comes from the read itself, INA226 status from `begin()`.
`status_ina` reports the first failing INA226 (accu before solar).

While a sensor is in error its value column carries the latest valid reading
with a random ±20% multiplier, so the chart keeps a plausible value; use the
status column to tell real data from filled-in data. Before the first valid
reading since boot the value is the error code itself. Filled-in values are not
averaged into the window, and a failing accu INA226 never changes the battery
state (publishing is not skipped on it).

Every publish interval sends **3 rows** to `/data`, in this order, whatever the
interval: **bottom** (min), **average**, **top** (max) of the window's valid
readings, each sensor on its own. With one sample per window (interval =
`DELAY_SAMPLING`) the three rows are equal. A failed publish resumes at the
first unsent row.

A window's status is the status of its last sample, the same in all 3 rows. OK
sends the window's bottom / average / top; error sends three latest-valid ±20%
values, sorted so bottom ≤ average ≤ top.
Turbidity is sent unscaled, so the dashboard formula must divide it by 10.

### `/cmd` types

Payload: `{"commandId":"…","sensorKey":"…","payload":{"type":"…", …}}`.
`payload` may also be a JSON string. `sensorKey` is read from the envelope,
or from `payload` if the envelope has none.

| `type`                  | Fields                                              | Effect                                                 |
| ----------------------- | --------------------------------------------------- | ------------------------------------------------------ |
| `set_interval`          | `intervalSeconds` (30..1800)                        | publish interval, applied after the next publish       |
| `reset`                 |                                                     | ack, then restart the master                           |
| `restart_slave`         |                                                     | restart the turbidity slave (reg 8)                    |
| `set_calibration_value` | `sensorKey`: `turbidity`; `m`, `c`                  | write turbidity slave regs 4-5, saved in its EEPROM    |
| `sync_time`             |                                                     | acked `success:false`, WTQ has no slave clock          |
| `get_status`            |                                                     | firmware version, uptime, interval, reset reason       |
| `set_profile`           | `bottom`, `top` (V)                                 | battery danger / warning thresholds                    |
| `calibrate`             | `sensorKey`: `turbidity`, `tinggi_muka_air` or null | stream to `/stream` every 3 s, up to 15 min            |
| `done-calibrate`        |                                                     | leave calibration mode                                 |

`set_calibration_value` needs a `sensorKey`; only `turbidity` is supported (m
-32.768..32.767, c -3276.8..3276.7). Any other key is acked `success:false`.

```json
{"commandId":"…","sensorKey":"turbidity","payload":"{\"type\":\"set_calibration_value\",\"m\":2.3,\"c\":1200}"}
```

Repeated (retained) `commandId` and OTA `jobId` are not executed twice; the
stored ack / report is resent instead.

> `set_calibration_value` changes the slave's calibrated value (reg 2), but
> the master reads reg 1 (DFRobot formula). Change the turbidity register in
> `main.cpp` to `TurbidityRegister::NTU_CALIB` if the slave calibration should be used.

### Code layout

| Path                         | Content                                            |
| ---------------------------- | -------------------------------------------------- |
| `main.cpp`                   | WDT, sensor setup, kernel start                    |
| `consts/global_config.h`     | per-device config, slave ids, INA226 addresses     |
| `consts/slave_registers.h`   | turbidity slave register map                       |
| `services/fsm_kernel.h`      | sample → average → publish loop, calibration mode  |
| `services/application.h`     | WiFi/MQTT connect, outbox, deferred OTA, sampling  |
| `services/mqtt_cmd_parser.h` | `/cmd`, `/ota`, `/ping` handling                   |
| `services/slave_client.h`    | Modbus writes to the turbidity slave               |
| `services/db.h`              | NVS storage                                        |
| `models/datastore.h`         | sensor object and CSV payload                      |
