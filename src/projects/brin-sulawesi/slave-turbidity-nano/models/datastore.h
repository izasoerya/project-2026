#if !defined(SENSOR_DATASTORE_H)
#define SENSOR_DATASTORE_H

#include <Arduino.h>
#include <math.h>
#include "task_context.h" // ModbusRegister map

// Register value for a sensor fault (0xFC19), same as the STM8 slave
constexpr int16_t REG_FAULT = -999;

// Scale a float to an int16 register (rounded, saturated), NAN -> REG_FAULT
inline uint16_t toRegister(float value, float scale)
{
    if (isnan(value))
        return static_cast<uint16_t>(REG_FAULT);
    const float scaled = value * scale;
    if (scaled >= 32767.0f)
        return 32767;
    if (scaled <= -32768.0f)
        return static_cast<uint16_t>(INT16_MIN);
    return static_cast<uint16_t>(static_cast<int16_t>(lroundf(scaled)));
}

struct SensorObject
{
    float turbidityAdc;  // averaged ADC
    float turbidityDf;   // NTU, DFRobot curve, NAN = fault
    float turbidityCal;  // NTU, y = m*x + c, NAN = fault
    float temperatureC;  // degC, NAN = fault

#if LOG_ENABLED
    void print(Print &out) const
    {
        out.print(F("ADC: "));
        out.print(turbidityAdc, 1);
        out.print(F(" | DF: "));
        out.print(turbidityDf, 1);
        out.print(F(" NTU | CAL: "));
        out.print(turbidityCal, 1);
        out.print(F(" NTU | T: "));
        out.print(temperatureC, 1);
        out.println(F(" C"));
    }
#endif
};

struct ModbusSensorAgregate
{
    SensorObject _sensor;
    CalibContext _calib;
    ModbusContext _mb;

    ModbusSensorAgregate(const SensorObject &s, const CalibContext &calib, const ModbusContext &mb)
        : _sensor(s), _calib(calib), _mb(mb) {}

    /**
     * Fill the full register map (see ModbusRegister in task_context.h).
     * Also reverts anything the master wrote to read-only / reserved registers.
     * @param datas buffer of at least ModbusRegister::COUNT registers
     * @return number of registers written (ModbusRegister::COUNT)
     */
    uint16_t toArray(uint16_t *datas) const
    {
        using namespace ModbusRegister;

        // Sensor
        datas[TURBIDITY_RAW] = static_cast<uint16_t>(lroundf(_sensor.turbidityAdc));
        datas[TURBIDITY_DFROBOT] = toRegister(_sensor.turbidityDf, 10.0f);
        datas[TURBIDITY_CALIB] = toRegister(_sensor.turbidityCal, 10.0f);
        datas[TEMPERATURE] = toRegister(_sensor.temperatureC, 10.0f);

        // Calibration
        datas[CALIB_M] = static_cast<uint16_t>(_calib.mX1000);
        datas[CALIB_C] = static_cast<uint16_t>(_calib.cX10);
        datas[RESERVED_6] = 0;
        datas[RESERVED_7] = 0;

        // Config
        datas[RESTART] = 0;
        datas[SLAVE_ID] = _mb.slaveId;
        datas[BAUD_RATE] = _mb.baudCode;

        return COUNT;
    }
};

#endif // SENSOR_DATASTORE_H
