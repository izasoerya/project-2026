#if !defined(SLAVE_CLIENT_H)
#define SLAVE_CLIENT_H

#include <Arduino.h>
#include <ModbusMaster.h>
#include "../consts/global_config.h"
#include "../consts/slave_registers.h"

/**
 * Writes to the turbidity slave's (rw) registers (FC06, the slave has no FC16).
 * Reads go through Modbustatics (SensorContext::turbidity), ModbusBuilder is read-only.
 */
class SlaveClient
{
private:
    static ModbusMaster &node(uint8_t slaveId)
    {
        static ModbusMaster instance;
        instance.begin(slaveId, GlobalConfig::mbSerial);
        return instance;
    }

    static bool check(uint8_t result, const char *what)
    {
        if (result == ModbusMaster::ku8MBSuccess)
            return true;
        Serial.printf("[ERROR] Slave %s failed, modbus error 0x%02X\n", what, result);
        return false;
    }

public:
    // Ask the slave to restart (it replies first, then reboots)
    static bool restart(uint8_t slaveId)
    {
        return check(node(slaveId).writeSingleRegister(TurbidityRegister::RESTART, 1), "restart");
    }

    /**
     * Turbidity calibration y = m*raw + c, stored in the slave EEPROM.
     * @param m slope NTU per ADC count (-32.768..32.767)
     * @param c offset NTU (-3276.8..3276.7)
     */
    static bool writeTurbidityCalibration(uint8_t slaveId, float m, float c)
    {
        const int16_t mReg = static_cast<int16_t>(lroundf(m * 1000.0f));
        const int16_t cReg = static_cast<int16_t>(lroundf(c * 10.0f));
        ModbusMaster &mb = node(slaveId);
        return check(mb.writeSingleRegister(TurbidityRegister::CALIB_M, static_cast<uint16_t>(mReg)), "calib m") &&
               check(mb.writeSingleRegister(TurbidityRegister::CALIB_C, static_cast<uint16_t>(cReg)), "calib c");
    }
};

#endif // SLAVE_CLIENT_H
