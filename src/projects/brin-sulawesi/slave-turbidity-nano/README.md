## Program Description

Modbus RTU slave that measures turbidity (DFRobot SEN0189-style analog sensor) and water temperature (10k NTC thermistor). It is the Arduino Nano port of `slave-turbidity` (STM8S003K3) and exposes **the same holding register map**, so a master can talk to either board without changes.

Board: **Arduino Nano (ATmega328P, 16 MHz, 5 V), old bootloader**. PlatformIO env: `brin-sulawesi-trb-nano`. Default slave ID is `DEVICE_SLAVE_ID` (1) at 9600 8N1. Both can be changed over Modbus.

Modbus slave library: [CMB27/ModbusRTUSlave](https://github.com/CMB27/ModbusRTUSlave) `^3.1.2`.

### Wiring

| Function             | Pin          | Note |
| -------------------- | ------------ | ---- |
| Modbus RX (RS485 RO) | D8           | Software UART |
| Modbus TX (RS485 DI) | D9           | Software UART |
| RS485 DE + /RE       | none         | Auto-direction module. For a MAX485 set `ModbusContext::PIN_DE` (e.g. `2`) |
| Turbidity sensor     | A0           | Analog out |
| Thermistor           | A1           | NTC from A1 to GND, 10k from 5V to A1 |
| Log output           | USB, 115200  | Hardware UART, the normal serial monitor |

The hardware UART (USB) is used only for logs, so you can upload and watch the serial monitor with the RS485 module connected. Build with `-D LOG_ENABLED=0` to remove logging.

The Modbus UART is chosen with `MODBUS_SERIAL_ALTSOFT` in `platformio.ini`. Both options use the same pins:

| Value | Library | Notes |
| ----- | ------- | ----- |
| `1` (default) | AltSoftSerial | Uses timer1 and keeps interrupts on. Works well at 4800, 9600 and 19200. D10 can't be used for PWM |
| `0` | SoftwareSerial | Turns interrupts off for each byte. Fine at 4800 and 9600, may drop bytes at 19200 |

### Device Feature

1. Turbidity raw ADC, DFRobot NTU and user-calibrated NTU (`y = m·x + c`), refreshed every 250 ms
2. Water temperature from the thermistor (Beta equation, B = 3950)
3. Sensor fault values (`-999`) for an out-of-range ADC, same as the STM8 slave
4. Calibration, slave ID and baud rate are stored in EEPROM and survive restart and power loss
5. Restart over Modbus (register 8)
6. Watchdog of 2 s (interrupt mode + software restart, see `utils/watchdog.h`)

The register map, formulas and EEPROM layout are in [docs/modbus-registers.md](docs/modbus-registers.md).

### Differences from the STM8 version

| Topic | STM8 (`slave-turbidity`) | Nano (this program) |
| ----- | ------------------------ | ------------------- |
| Maths | Integer only, ±0.1 NTU vs the float formula | Float. Results are rounded to the register scale |
| Calibrated NTU input `x` | Register 0 (integer ADC) | Float average of the ADC (register 0 is this value rounded) |
| Temperature | 33-point lookup table | Beta equation. Same divider, values differ by up to about 1 °C from the table |
| Invalid write | Exception `0x02` / `0x03` | Acked, then the register reads back its previous value (see below) |
| Function codes | `0x03`, `0x06` | `0x03`, `0x06`, `0x10` |
| Restart | WWDG | Software restart (jump to address 0), works with any bootloader |

ModbusRTUSlave has no hook to reject a write before it replies. So a write to a read-only or reserved register, or an out-of-range value, is acknowledged. The slave then ignores it and restores the register right after the reply. Masters should read the register back to confirm a configuration write.

### Upload

```bash
pio run -e brin-sulawesi-trb-nano -t upload
```

The env uses `board = nanoatmega328` (old bootloader, uploads at 57600). For a Nano with Optiboot, change it to `nanoatmega328new`. The firmware works the same on both.

The watchdog never does a hardware reset. With the old bootloader, a watchdog reset makes the board restart over and over until the power is cut. Instead, on a timeout (or a write of `1` to register 8) the firmware jumps back to the start of the program. After that kind of restart the boot log shows `MCUSR 0x0`.
