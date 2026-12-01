#if !defined(CONFIG_H)
#define CONFIG_H

#include <Arduino.h>

#ifndef DEVICE_SLAVE_ID
#define DEVICE_SLAVE_ID 1
#endif

/**
 * Arduino Nano (ATmega328P, 16 MHz, 5 V) wiring
 *  - Logs on the hardware UART = USB serial monitor, LOG_BAUD_RATE.
 *    Set LOG_ENABLED 0 to remove all logging.
 *  - Modbus RS485 on a software UART, same pins for both backends:
 *      RX D8 (RS485 RO), TX D9 (RS485 DI)
 *    MODBUS_SERIAL_ALTSOFT 1 (default): AltSoftSerial, timer1 input capture, full duplex,
 *      keeps interrupts enabled. Fixed pins D8/D9, PWM on D10 is unusable.
 *    MODBUS_SERIAL_ALTSOFT 0: SoftwareSerial. Blocks interrupts for a whole byte,
 *      fine at 4800 / 9600, marginal at 19200.
 *  - RS485 direction: PIN_DE = -1 for an auto-direction module (same as the STM8 slave).
 *    For a MAX485 set PIN_DE to the pin wired to DE + /RE (tied together), e.g. D2.
 *  - Turbidity sensor (DFRobot SEN0189 analog out) on A0.
 *  - 10k NTC thermistor on A1: NTC from A1 to GND, 10k series resistor from 5V to A1.
 */
#ifndef LOG_ENABLED
#define LOG_ENABLED 1
#endif

#ifndef MODBUS_SERIAL_ALTSOFT
#define MODBUS_SERIAL_ALTSOFT 1
#endif

#if MODBUS_SERIAL_ALTSOFT
#include <AltSoftSerial.h>
static AltSoftSerial mbSerial; // RX D8, TX D9 (fixed by timer1)
#else
#include <SoftwareSerial.h>
static SoftwareSerial mbSerial(8, 9); // RX D8, TX D9
#endif

#if LOG_ENABLED
#define LogSerial Serial
#define LOG(...) LogSerial.print(__VA_ARGS__)
#define LOGLN(...) LogSerial.println(__VA_ARGS__)
#else
#define LOG(...)
#define LOGLN(...)
#endif

namespace GlobalConfig
{
    constexpr uint8_t SLAVE_ID = DEVICE_SLAVE_ID;
    constexpr uint8_t BAUD_CODE = 1; // 9600, see ModbusRegister::BAUD_TABLE
    constexpr uint16_t MAX_REGISTER_MODBUS = 11; // register count (0..10), see ModbusRegister
    constexpr uint32_t LOG_BAUD_RATE = 115200;   // USB serial monitor

    constexpr uint32_t SENSOR_PERIOD = 250; // sensor registers refresh, in ms
    constexpr uint32_t LOG_PERIOD = 5000;   // sensor values to the log, in ms (0 = never)

    // Calibration y = m*x + c defaults (registers 4-5)
    constexpr int16_t CALIB_M_X1000 = 1000; // 1.000 NTU per ADC count
    constexpr int16_t CALIB_C_X10 = 0;      // 0.0 NTU
}

#endif // CONFIG_H
