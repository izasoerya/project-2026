#if !defined(MODBUS_SENSOR_H)
#define MODBUS_SENSOR_H

#include <Arduino.h>
#include "SensorBuilder.h"
#include "../base_sensor.h"

class ModbustaticsInterface : public BaseSensor
{
protected:
    ModbustaticsInterface(unsigned char id, const char *name)
        : BaseSensor(id, name) {}

public:
    ~ModbustaticsInterface() override = default;

    virtual void begin() = 0;
    virtual ReadResult rawRead() = 0; // register value + ModbusMaster status code
};

class Modbustatics : public ModbustaticsInterface
{
private:
    const uint16_t _address;
    ModbusRTUBuilder _modbusConfig;
    const std::function<float(float)> _interceptor;

public:
    Modbustatics(
        unsigned char id, const char *name,
        Stream &stream, uint16_t address,
        const std::function<float(float)> interceptor = nullptr)
        : ModbustaticsInterface(id, name),
          _address(address),
          _modbusConfig(ModbusRTUBuilder(stream)),
          _interceptor(interceptor) {}

    ~Modbustatics() override = default;

    void begin() override
    {
        _modbusConfig.setSlaveId(_id).setFunctionCode(0x03).setAddress(_address).setLengthAddress(1);
        _modbusConfig.connect();
    }

    float read() override
    {
        ReadResult res = _modbusConfig.read(0);
        if (res.isOk())
        {
            if (_interceptor != nullptr)
                return _interceptor(res.value);
            return res.value;
        }
        else
            return res.error;
    }

    ReadResult rawRead() override
    {
        return _modbusConfig.read(0);
    }
};

class MockModbustatics : public ModbustaticsInterface
{
private:
    const std::function<float(float)> _interceptor;
    uint16_t _value;
    uint8_t _error = ModbusMaster::ku8MBSuccess;

public:
    static constexpr uint16_t DEFAULT_VALUE = 123;

    MockModbustatics(
        unsigned char id, const char *name,
        uint16_t value = DEFAULT_VALUE,
        const std::function<float(float)> interceptor = nullptr)
        : ModbustaticsInterface(id, name),
          _interceptor(interceptor),
          _value(value) {}

    MockModbustatics(
        unsigned char id, const char *name,
        Stream &stream, uint16_t address,
        const std::function<float(float)> interceptor = nullptr)
        : ModbustaticsInterface(id, name),
          _interceptor(interceptor),
          _value(DEFAULT_VALUE) {}

    ~MockModbustatics() override = default;

    void begin() override {}

    float read() override
    {
        ReadResult res = rawRead();
        if (!res.isOk())
            return res.error;
        if (_interceptor != nullptr)
            return _interceptor(res.value);
        return res.value;
    }

    ReadResult rawRead() override
    {
        ReadResult res;
        res.value = _error == ModbusMaster::ku8MBSuccess ? _value : 0;
        res.error = _error;
        return res;
    }

    void setValue(uint16_t value) { _value = value; }
    void setError(uint8_t error) { _error = error; } // e.g. ModbusMaster::ku8MBResponseTimedOut
};

#endif // MODBUS_SENSOR_H
