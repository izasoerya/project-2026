#if !defined(SLAVE_REGISTERS_H)
#define SLAVE_REGISTERS_H

#include <Arduino.h>

/**
 * Holding register map of the turbidity slave (slave-turbidity, STM8S003).
 * MUST match slave-turbidity/docs/modbus-registers.md.
 * Only FC03 (read) and FC06 (write single) are supported, so every write is one register.
 */
namespace TurbidityRegister
{
    constexpr uint16_t RAW = 0;         // (r)  averaged ADC 0..1023
    constexpr uint16_t NTU_DFROBOT = 1; // (r)  int16, NTU x10, DFRobot curve (read by turb_list)
    constexpr uint16_t NTU_CALIB = 2;   // (r)  int16, NTU x10, y = m*raw + c
    constexpr uint16_t TEMPERATURE = 3; // (r)  int16, degC x10
    constexpr uint16_t CALIB_M = 4;     // (rw) int16, slope x1000
    constexpr uint16_t CALIB_C = 5;     // (rw) int16, offset NTU x10
    constexpr uint16_t RESTART = 8;     // (rw) write 1 to restart
    constexpr uint16_t SLAVE_ID = 9;    // (rw) 1..247
    constexpr uint16_t BAUD_RATE = 10;  // (rw) 0 = 4800, 1 = 9600, 2 = 19200

    constexpr int16_t FAULT = -999; // regs 1-3 when the sensor is disconnected / saturated
}

#endif // SLAVE_REGISTERS_H
