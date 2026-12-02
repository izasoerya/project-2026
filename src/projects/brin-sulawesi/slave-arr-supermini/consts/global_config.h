#if !defined(CONFIG_H)
#define CONFIG_H

#include <Arduino.h>

#ifndef DEVICE_SLAVE_ID
#define DEVICE_SLAVE_ID 1
#endif

/**
 * ESP32-C3 SuperMini wiring (same board as master-arr), Modbus only, no WiFi
 *  - Modbus RS485 on hardware UART1: RX GPIO1 (RS485 RO), TX GPIO0 (RS485 DI).
 *  - Logs on the native USB CDC (Serial, ARDUINO_USB_CDC_ON_BOOT=1), 115200.
 *    Separate from the bus, so nothing but Modbus frames ever goes out on it.
 *  - Tipping bucket reed switch from GPIO5 to GND.
 *  - Status LED on GPIO8 (onboard), toggles every second.
 */
HardwareSerial &mbSerial = Serial1;
auto &LogSerial = Serial; // USB CDC (HWCDC)

namespace GlobalConfig
{
    constexpr uint32_t WDT_TIMEOUT_S = 60;              // task watchdog, in s
    constexpr uint32_t TIP_SAVE_PERIOD = 10UL * 1000UL; // min time between tip count flash writes, in ms
    constexpr uint8_t PIN_LED = 8;                      // onboard LED

    constexpr uint8_t SLAVE_ID = DEVICE_SLAVE_ID;
    constexpr uint32_t MODBUS_BAUD_RATE = 9600;
    constexpr const uint16_t MAX_REGISTER_MODBUS = 16; // register count (0..15), see ModbusRegister
    constexpr uint32_t LOG_BAUD_RATE = 115200;

    // Clock (set by the master through the UNIX_TIME registers)
    constexpr const char *TIMEZONE = "WITA-8";        // POSIX TZ, UTC+8 (Sulawesi)
    constexpr uint32_t MIN_VALID_UNIX = 1704067200UL; // 2024-01-01 00:00 UTC, older = clock not set
}

#endif // CONFIG_H
