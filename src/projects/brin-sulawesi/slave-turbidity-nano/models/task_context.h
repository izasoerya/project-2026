#if !defined(TASK_CONTEXT_H)
#define TASK_CONTEXT_H

#include <Arduino.h>
#include "../consts/global_config.h"

/**
 * Holding register map, identical to the STM8 slave-turbidity (docs/modbus-registers.md).
 * All registers are 16-bit, "signed" values are int16 two's complement.
 */
namespace ModbusRegister
{
    constexpr uint16_t TURBIDITY_RAW = 0;     // (r)  averaged ADC, 0..1023
    constexpr uint16_t TURBIDITY_DFROBOT = 1; // (r)  signed, NTU x10, DFRobot curve
    constexpr uint16_t TURBIDITY_CALIB = 2;   // (r)  signed, NTU x10, y = m*x + c
    constexpr uint16_t TEMPERATURE = 3;       // (r)  signed, degC x10
    constexpr uint16_t CALIB_M = 4;           // (rw) signed, slope x1000
    constexpr uint16_t CALIB_C = 5;           // (rw) signed, offset NTU x10
    constexpr uint16_t RESERVED_6 = 6;        // reads 0
    constexpr uint16_t RESERVED_7 = 7;        // reads 0
    constexpr uint16_t RESTART = 8;           // (rw) write 1 to restart, reads 0
    constexpr uint16_t SLAVE_ID = 9;          // (rw) 1..247
    constexpr uint16_t BAUD_RATE = 10;        // (rw) baud code, see BAUD_TABLE

    constexpr uint16_t COUNT = GlobalConfig::MAX_REGISTER_MODBUS;
    static_assert(BAUD_RATE < COUNT, "MAX_REGISTER_MODBUS too small for register map");

    constexpr uint32_t BAUD_TABLE[] = {4800, 9600, 19200};
    constexpr uint8_t BAUD_COUNT = sizeof(BAUD_TABLE) / sizeof(BAUD_TABLE[0]);

    inline uint32_t codeToBaud(uint8_t code)
    {
        return code < BAUD_COUNT ? BAUD_TABLE[code] : BAUD_TABLE[GlobalConfig::BAUD_CODE];
    }
}

// Modbus settings, persisted in EEPROM (see DB)
struct ModbusContext
{
    static constexpr int8_t PIN_DE = -1; // -1 = auto-direction RS485 module, else DE + /RE pin

    uint8_t slaveId = GlobalConfig::SLAVE_ID;
    uint8_t baudCode = GlobalConfig::BAUD_CODE;

    uint32_t baudRate() const { return ModbusRegister::codeToBaud(baudCode); }
};

// User calibration y = m*x + c, kept in the register scale so it round-trips exactly
struct CalibContext
{
    int16_t mX1000 = GlobalConfig::CALIB_M_X1000;
    int16_t cX10 = GlobalConfig::CALIB_C_X10;

    float m() const { return mX1000 / 1000.0f; }
    float c() const { return cX10 / 10.0f; }
};

struct SensorContext
{
    static constexpr uint8_t PIN_TURBIDITY = A0;
    static constexpr uint8_t PIN_THERMISTOR = A1;
    static constexpr uint8_t NUM_SAMPLES = 16; // ADC oversampling per reading

    float turbidityAdc = 0;   // averaged ADC (float, no rounding)
    float temperatureC = NAN; // NAN = thermistor fault
};

#endif // TASK_CONTEXT_H
