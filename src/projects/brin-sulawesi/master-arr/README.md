## Master Program ARR

This program is used to interact with slave-arr program. This program contain
logic to read/write data using modbus RTU and is connected with MQTT to push
data to server and doing some command with it for 2 ways communication.

### MQTT Feature

1. Push data sensor/system log to mqtt broker
2. Ping this device
3. OTA over mqtt
4. Calibration for some supported sensor
5. Set interval push data to mqtt
6. Publish timeout for each try
7. Retry publish in case of fail publish
8. Able to ignore bad MQTT command or ACK from broker

### Modbus RTU Feature

1. Sync clock using regs 3-4
2. Fetch data tipping/day
3. Reset slave

### Device Feature

1. Log sensor data rain mm/day, voltage in accu, and input
2. Log system data (rssi, free heap, minfree heap, largest block)
3. Timeout and restart in case of WiFi cant connect
4. WDT in 60 second.

### Data contract (must match the dashboard)

`/data` and `/stream` CSV columns, in this order — register the sensors on the
dashboard in the same order (see `docs/arr-1.md` section 2):

| Col | Key                  | Value                                  |
| --- | -------------------- | -------------------------------------- |
| 1   | `latitude`           | `ARR_LATITUDE` (fixed, per DEVICE_ID)  |
| 2   | `longitude`          | `ARR_LONGITUDE` (fixed, per DEVICE_ID) |
| 3   | `curah_hujan`        | mm since local 00:00 (TIP_DAY × 0.2 mm) |
| 4   | `v_accu`             | accu voltage (avg of window)           |
| 5   | `v_panel`            | solar/input voltage (avg of window)    |
| 6   | `rssi`               | dBm                                    |
| 7   | `free_heap`          | bytes                                  |
| 8   | `min_free_heap`      | bytes                                  |
| 9   | `largest_block_heap` | bytes                                  |

Negative values are error codes (modbus error / `-226` INA not responding).

### `/cmd` types

`set_interval` (`intervalSeconds`, 10..1800), `reset`, `restart_slave`, `sync_time`,
`get_status`, `set_profile` (`bottom`, `top` in V), `calibrate` (`sensorKey`
`curah_hujan` or null, streams to `/stream` up to 15 min), `done-calibrate`.
Every command with a `commandId` is acked; repeated (retained) `commandId` / OTA
`jobId` are not executed twice, the stored ack/report is resent.
