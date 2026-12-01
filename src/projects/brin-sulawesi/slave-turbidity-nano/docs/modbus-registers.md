# Slave Turbidity Nano — Modbus Register Map

Modbus RTU slave running on an Arduino Nano (ATmega328P). The register map is the same as `slave-turbidity` (STM8S003K3).

## Serial settings

| Parameter     | Default             |
| ------------- | ------------------- |
| Slave ID      | `1`                 |
| Baud rate     | `9600`              |
| Frame         | 8 data bits, no parity, 1 stop bit (8N1), fixed by the software UART |
| Pins          | RX D8, TX D9 (AltSoftSerial by default, or SoftwareSerial) |
| Flow control  | Automatic (`ModbusContext::PIN_DE = -1`). Set `PIN_DE` in `models/task_context.h` for a manual DE/RE pin. |

## Supported function codes

| Code   | Name                              |
| ------ | --------------------------------- |
| `0x03` | Read Holding Registers            |
| `0x06` | Write Single Register             |
| `0x10` | Write Multiple Registers          |

Addresses `>= 11` return exception `0x02` (Illegal Data Address).

## Holding registers

All registers are 16-bit. "signed" means the value is an `int16` sent as two's complement (for example `0xFFFF` = `-1`).

| Addr | Name                    | Access | Type     | Scale  | Unit    | Default | Description |
| ---- | ----------------------- | ------ | -------- | ------ | ------- | ------- | ----------- |
| 0    | Turbidity raw           | R      | uint16   | 1      | ADC     | –       | Average of 16 ADC samples, rounded, `0..1023` |
| 1    | Turbidity (DFRobot)     | R      | signed   | ×10    | NTU     | –       | DFRobot formula, clamped to `0..3000.0` NTU |
| 2    | Turbidity (calibrated)  | R      | signed   | ×10    | NTU     | –       | User calibration `y = m·x + c`, `x` = averaged ADC |
| 3    | Temperature             | R      | signed   | ×10    | °C      | –       | Thermistor reading, e.g. `253` = 25.3 °C |
| 4    | Calibration `m`         | R/W    | signed   | ×1000  | NTU/ADC | `1000`  | Slope, e.g. `-8600` = -8.600 NTU per ADC count |
| 5    | Calibration `c`         | R/W    | signed   | ×10    | NTU     | `0`     | Offset, e.g. `30000` = 3000.0 NTU |
| 6    | *Reserved*              | –      | –        | –      | –       | `0`     | Reads `0` |
| 7    | *Reserved*              | –      | –        | –      | –       | `0`     | Reads `0` |
| 8    | Restart                 | R/W    | uint16   | –      | –       | `0`     | Write `1` to restart the MCU (after it replies) |
| 9    | Slave ID                | R/W    | uint16   | –      | –       | `1`     | `1..247`. Used from the next request on |
| 10   | Baud rate               | R/W    | enum     | –      | –       | `1`     | `0` = 4800, `1` = 9600, `2` = 19200 |

Registers 0–3 are updated every 250 ms.

### Turbidity formulas

**Register 1 (DFRobot):**

```
V   = adc × 5.0 / 1024               (Turbidity::ADC_VREF)
NTU = -1120.4·V² + 5742.3·V - 4352.9
```

Values below 0 NTU (V above about 4.2 V, clear water) read as `0`. Values above 3000 NTU (V below about 2.5 V) read as `30000`.

**Register 2 (self calibration):**

```
NTU = (m_reg / 1000) × adc + (c_reg / 10)      register = round(NTU × 10)
```

With the defaults (`m = 1.000`, `c = 0`), register 2 reads about `raw × 10`. Results outside the int16 range saturate at `32767` / `-32768`.

**Calibration example:** two reference samples give raw `820` at `0 NTU` and raw `500` at `1000 NTU`.

```
m = (1000 - 0) / (500 - 820) = -3.125   -> write -3125  (0xF3CB) to reg 4
c = 0 - m × 820             = 2562.5   -> write 25625  (0x6419) to reg 5
```

### Temperature

10k NTC, B = 3950, from A1 to GND with a 10k series resistor to 5 V:

```
R = 10000 × adc / (1023 - adc)
T = 1 / (1/298.15 + ln(R / 10000) / 3950) - 273.15
```

### Fault values

| Register    | Fault value         | Meaning |
| ----------- | ------------------- | ------- |
| 1, 2        | `-999` (`0xFC19`)   | Turbidity ADC `< 16` (sensor disconnected or shorted) or `>= 1008` (saturated) |
| 3           | `-999` (`0xFC19`)   | Thermistor ADC out of range |

### Write rules

ModbusRTUSlave has no write validation, so the slave cannot answer a bad write with an exception like the STM8 version. A bad write is acknowledged, then reverted right after the reply:

| Write                               | Result |
| ----------------------------------- | ------ |
| To registers 0–3, 6, 7              | Ignored, reads back the measured value / `0` |
| Reg 8 value not `0` or `1`          | Ignored, reads back `0` |
| Reg 9 value outside `1..247`        | Ignored, reads back the current ID |
| Reg 10 value outside `0..2`         | Ignored, reads back the current baud code |

Read the register back to confirm a configuration write.

Changes to registers 8, 9 and 10 take effect **after** the slave has sent its reply. The reply still uses the old slave ID and baud rate. After a slave ID or baud change, the master must use the new settings.

## Persistence

Registers 4, 5, 9 and 10 are saved in the ATmega328P EEPROM (`services/db.h`). They keep their values through a restart (register 8) or a power cycle.

- Only bytes that changed are written (`EEPROM.update`), which limits wear (about 100k cycles per byte).
- Register 8 (restart) is not saved. It always reads `0` after boot.
- On first boot (blank EEPROM), or after the layout version changes, all saved registers are reset to their defaults.
- If a saved slave ID or baud code is outside its valid range, the slave uses the default at boot.

EEPROM layout (same as the STM8 version, offset from address 0):

| Offset | Size | Content |
| ------ | ---- | ------- |
| 0      | 1    | Magic `0xA5` |
| 1      | 1    | Layout version |
| 2      | 2    | Calibration `m` (big endian) |
| 4      | 2    | Calibration `c` (big endian) |
| 6      | 1    | Slave ID |
| 7      | 1    | Baud rate index |

**Recovery:** if the slave ID or baud rate is unknown, either open the USB serial monitor at 115200 (the log prints both at boot), or clear EEPROM address 0 (any sketch with `EEPROM.write(0, 0)`), then upload this firmware again. On the next boot the slave restores the defaults: ID `1` and 9600 baud.

## Example frames

Read registers 0–5 from slave 1:

```
TX: 01 03 00 00 00 06 C5 C8
RX: 01 03 0C <raw> <dfrobot> <calib> <temp> <m> <c> <crc lo> <crc hi>
```

Change the baud rate to 19200:

```
TX: 01 06 00 0A 00 02 <crc lo> <crc hi>
RX: echo of the request (sent at 9600), then the slave switches to 19200
```
