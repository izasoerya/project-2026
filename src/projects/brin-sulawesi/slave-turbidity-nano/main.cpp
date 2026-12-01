#include <Arduino.h>
#include <ModbusRTUSlave.h>

#include "consts/global_config.h"
#include "models/task_context.h"
#include "models/datastore.h"
#include "services/db.h"
#include "services/thermistor.h"
#include "services/turbidity.h"
#include "utils/watchdog.h"

static void handlerSensors(SensorContext &sensorCtx);
static void handlerWrites(uint16_t *regs, ModbusRTUSlave &mb, ModbusContext &mbCtx, CalibContext &calibCtx);
static void handlerReads(uint16_t *holdingRegisters,
                         const SensorContext &sensorCtx,
                         const CalibContext &calibCtx,
                         const ModbusContext &mbCtx);
static SensorObject buildSensorObject(const SensorContext &sensorCtx, const CalibContext &calibCtx);

static SensorContext sensorCtx;
static CalibContext calibCtx;
static ModbusContext mbCtx;
static ModbusRTUSlave mb(mbSerial, ModbusContext::PIN_DE);
static uint16_t holdingRegisters[ModbusRegister::COUNT] = {};

void setup()
{
#if LOG_ENABLED
    LogSerial.begin(GlobalConfig::LOG_BAUD_RATE);
    LOG(F("\n[INFO] Boot, MCUSR 0x"));
    LOGLN(MCUSR, HEX);
#endif
    MCUSR = 0;
    Watchdog::begin();

    if (DB::begin())
        LOGLN(F("[INFO] EEPROM blank or old layout, defaults written"));
    calibCtx = DB::getCalib();
    mbCtx = DB::getModbus();

    handlerSensors(sensorCtx);
    handlerReads(holdingRegisters, sensorCtx, calibCtx, mbCtx);

    mbSerial.begin(mbCtx.baudRate()); // software UART: always 8N1
    mb.configureHoldingRegisters(holdingRegisters, ModbusRegister::COUNT);
    mb.begin(mbCtx.slaveId, mbCtx.baudRate());

    LOG(F("[INFO] Init modbus slave id "));
    LOG(mbCtx.slaveId);
    LOG(F(" @ "));
    LOG(mbCtx.baudRate());
    LOG(MODBUS_SERIAL_ALTSOFT ? F(" baud (AltSoftSerial D8/D9), calib m=") : F(" baud (SoftwareSerial D8/D9), calib m="));
    LOG(calibCtx.m(), 3);
    LOG(F(" c="));
    LOGLN(calibCtx.c(), 1);
}

void loop()
{
    Watchdog::feed();

    // poll() returns after the reply went out, so new settings never affect the reply itself
    if (mb.poll())
        handlerWrites(holdingRegisters, mb, mbCtx, calibCtx);

    static uint32_t lastSensor = 0;
    if (millis() - lastSensor >= GlobalConfig::SENSOR_PERIOD)
    {
        lastSensor = millis();
        handlerSensors(sensorCtx);
        handlerReads(holdingRegisters, sensorCtx, calibCtx, mbCtx);
    }

#if LOG_ENABLED
    static uint32_t lastLog = 0;
    if (GlobalConfig::LOG_PERIOD > 0 && millis() - lastLog >= GlobalConfig::LOG_PERIOD)
    {
        lastLog = millis();
        buildSensorObject(sensorCtx, calibCtx).print(LogSerial);
    }
#endif
}

// Sample both analog sensors (16x oversampled each, ~4 ms total)
static void handlerSensors(SensorContext &sensorCtx)
{
    sensorCtx.turbidityAdc = Turbidity::readAdc(SensorContext::PIN_TURBIDITY, SensorContext::NUM_SAMPLES);
    const float thermAdc = Turbidity::readAdc(SensorContext::PIN_THERMISTOR, SensorContext::NUM_SAMPLES);
    sensorCtx.temperatureC = Thermistor::celsius(thermAdc);
}

static SensorObject buildSensorObject(const SensorContext &sensorCtx, const CalibContext &calibCtx)
{
    const float adc = sensorCtx.turbidityAdc;
    return SensorObject{
        .turbidityAdc = adc,
        .turbidityDf = Turbidity::dfrobotNtu(adc),
        .turbidityCal = Turbidity::calibratedNtu(adc, calibCtx.m(), calibCtx.c()),
        .temperatureC = sensorCtx.temperatureC,
    };
}

// Update modbus registers value (whole map, also reverts writes to read-only registers)
static void handlerReads(
    uint16_t *holdingRegisters,
    const SensorContext &sensorCtx,
    const CalibContext &calibCtx,
    const ModbusContext &mbCtx)
{
    ModbusSensorAgregate agregate(buildSensorObject(sensorCtx, calibCtx), calibCtx, mbCtx);
    agregate.toArray(holdingRegisters);
}

/**
 * Apply writes from the master to the (rw) registers, persist them, then refresh the whole
 * register image: invalid values and writes to read-only registers are reverted.
 *
 * The library has no write validation hook, so a bad write is acked (no exception like the
 * STM8 slave) and the register reads back its previous value.
 */
static void handlerWrites(uint16_t *regs, ModbusRTUSlave &mb, ModbusContext &mbCtx, CalibContext &calibCtx)
{
    using namespace ModbusRegister;

    // Calibration (any int16)
    const int16_t newM = static_cast<int16_t>(regs[CALIB_M]);
    const int16_t newC = static_cast<int16_t>(regs[CALIB_C]);
    if (newM != calibCtx.mX1000 || newC != calibCtx.cX10)
    {
        calibCtx.mX1000 = newM;
        calibCtx.cX10 = newC;
        DB::saveCalib(calibCtx);
        LOG(F("[INFO] Calib m="));
        LOG(calibCtx.m(), 3);
        LOG(F(" c="));
        LOGLN(calibCtx.c(), 1);
    }

    // Slave id (1..247)
    bool reconfigure = false;
    if (regs[SLAVE_ID] != mbCtx.slaveId)
    {
        if (DB::validSlaveId(regs[SLAVE_ID]))
        {
            LOG(F("[INFO] Modbus slave id "));
            LOG(mbCtx.slaveId);
            LOG(F(" -> "));
            LOGLN(regs[SLAVE_ID]);
            mbCtx.slaveId = static_cast<uint8_t>(regs[SLAVE_ID]);
            reconfigure = true;
        }
        else
        {
            LOG(F("[ERROR] Invalid slave id: "));
            LOGLN(regs[SLAVE_ID]);
        }
    }

    // Baud code (0: 4800, 1: 9600, 2: 19200)
    if (regs[BAUD_RATE] != mbCtx.baudCode)
    {
        if (DB::validBaudCode(regs[BAUD_RATE]))
        {
            LOG(F("[INFO] Modbus baud "));
            LOG(mbCtx.baudRate());
            LOG(F(" -> "));
            LOGLN(codeToBaud(regs[BAUD_RATE]));
            mbCtx.baudCode = static_cast<uint8_t>(regs[BAUD_RATE]);
            reconfigure = true;
        }
        else
        {
            LOG(F("[ERROR] Invalid baud code: "));
            LOGLN(regs[BAUD_RATE]);
        }
    }

    // Persist before a restart so it keeps the latest configuration (unchanged bytes are skipped)
    if (reconfigure)
        DB::saveModbus(mbCtx);

    // Restart (1), any other value is reverted
    if (regs[RESTART] == 1)
    {
        LOGLN(F("[INFO] Modbus restart requested"));
#if LOG_ENABLED
        LogSerial.flush();
#endif
        Watchdog::restartNow();
    }

    if (reconfigure)
    {
        mbSerial.flush(); // the ack is already out, make sure the UART is empty
        mbSerial.end();
        mbSerial.begin(mbCtx.baudRate());
        mb.begin(mbCtx.slaveId, mbCtx.baudRate()); // new id + frame timing
    }

    handlerReads(regs, sensorCtx, calibCtx, mbCtx);
}
