#if !defined(DB_H)
#define DB_H

#include <Arduino.h>
#include <EEPROM.h>
#include "../consts/global_config.h"
#include "../models/task_context.h"

/**
 * Persistent settings in the ATmega328P EEPROM (1 KB, ~100k writes per byte).
 * Same layout as the STM8 slave (offset from address 0):
 *   0 : magic 0xA5
 *   1 : layout version
 *   2 : calib m  (int16, big endian)
 *   4 : calib c  (int16, big endian)
 *   6 : slave id (uint8)
 *   7 : baud code (uint8)
 * EEPROM.update() only writes bytes that changed, which limits wear.
 */
class DB
{
private:
    static constexpr uint8_t MAGIC = 0xA5;
    static constexpr uint8_t LAYOUT_VERSION = 1; // bump when the layout changes -> defaults on next boot

    static constexpr int ADDR_MAGIC = 0;
    static constexpr int ADDR_VERSION = 1;
    static constexpr int ADDR_CALIB_M = 2;
    static constexpr int ADDR_CALIB_C = 4;
    static constexpr int ADDR_SLAVE_ID = 6;
    static constexpr int ADDR_BAUD_CODE = 7;

    static void writeU16(int addr, uint16_t value)
    {
        EEPROM.update(addr, static_cast<uint8_t>(value >> 8));
        EEPROM.update(addr + 1, static_cast<uint8_t>(value & 0xFF));
    }

    static uint16_t readU16(int addr)
    {
        return (static_cast<uint16_t>(EEPROM.read(addr)) << 8) | EEPROM.read(addr + 1);
    }

public:
    static bool validSlaveId(uint16_t id) { return id >= 1 && id <= 247; }
    static bool validBaudCode(uint16_t code) { return code < ModbusRegister::BAUD_COUNT; }

    /**
     * Blank EEPROM or another layout version: write all defaults.
     * @return true if the defaults were written
     */
    static bool begin()
    {
        if (EEPROM.read(ADDR_MAGIC) == MAGIC && EEPROM.read(ADDR_VERSION) == LAYOUT_VERSION)
            return false;

        saveCalib(CalibContext());
        saveModbus(ModbusContext());
        // Header last: a power loss during the defaults write redoes it on the next boot
        EEPROM.update(ADDR_VERSION, LAYOUT_VERSION);
        EEPROM.update(ADDR_MAGIC, MAGIC);
        return true;
    }

    // ---------- Calibration y = m*x + c (any int16 is valid) ----------
    static void saveCalib(const CalibContext &calib)
    {
        writeU16(ADDR_CALIB_M, static_cast<uint16_t>(calib.mX1000));
        writeU16(ADDR_CALIB_C, static_cast<uint16_t>(calib.cX10));
    }

    static CalibContext getCalib()
    {
        CalibContext calib;
        calib.mX1000 = static_cast<int16_t>(readU16(ADDR_CALIB_M));
        calib.cX10 = static_cast<int16_t>(readU16(ADDR_CALIB_C));
        return calib;
    }

    // ---------- Modbus slave id (1..247) and baud code (0..2) ----------
    static void saveModbus(const ModbusContext &mb)
    {
        EEPROM.update(ADDR_SLAVE_ID, mb.slaveId);
        EEPROM.update(ADDR_BAUD_CODE, mb.baudCode);
    }

    // Stored values outside their range fall back to the defaults
    static ModbusContext getModbus()
    {
        ModbusContext mb;
        const uint8_t id = EEPROM.read(ADDR_SLAVE_ID);
        const uint8_t code = EEPROM.read(ADDR_BAUD_CODE);
        if (validSlaveId(id))
            mb.slaveId = id;
        if (validBaudCode(code))
            mb.baudCode = code;
        return mb;
    }
};

#endif // DB_H
