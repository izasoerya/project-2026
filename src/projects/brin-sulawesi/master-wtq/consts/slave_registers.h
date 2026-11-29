#if !defined(SLAVE_REGISTERS_H)
#define SLAVE_REGISTERS_H

#include <Arduino.h>

namespace TurbidityRegister
{
    constexpr uint16_t RAW = 0;         // (r)  averaged ADC 0..1023
    constexpr uint16_t NTU_DFROBOT = 1; // (r)  int16, NTU x10, DFRobot curve (read by main.cpp)
    constexpr uint16_t NTU_CALIB = 2;   // (r)  int16, NTU x10, y = m*raw + c
    constexpr uint16_t TEMPERATURE = 3; // (r)  int16, degC x10
    constexpr uint16_t CALIB_M = 4;     // (rw) int16, slope x1000
    constexpr uint16_t CALIB_C = 5;     // (rw) int16, offset NTU x10
    constexpr uint16_t RESTART = 8;     // (rw) write 1 to restart
    constexpr uint16_t SLAVE_ID = 9;    // (rw) 1..247
    constexpr uint16_t BAUD_RATE = 10;  // (rw) 0 = 4800, 1 = 9600, 2 = 19200

    constexpr int16_t FAULT = -999; // regs 1-3 when the sensor is disconnected / saturated
}

namespace AWLRRegister
{
    constexpr uint16_t DISTANCE_PROCESSED = 0x0100; // (r)  uint16, mm, filtered by the module, ~500 ms (read by main.cpp)
    constexpr uint16_t DISTANCE_REALTIME = 0x0101;  // (r)  uint16, mm, unfiltered, ~100 ms
    constexpr uint16_t TEMPERATURE = 0x0102;        // (r)  uint16, degC x10, 0.5 degC resolution
    constexpr uint16_t SLAVE_ID = 0x0200;           // (rw) 0x01..0xFE, default 0x01, 0xFF = broadcast
    constexpr uint16_t BAUD_RATE = 0x0201;          // (rw) code, see Baud, default 0x03 (9600)
}

#endif // SLAVE_REGISTERS_H
