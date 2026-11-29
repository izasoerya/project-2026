#include <Arduino.h>
#include <ModbusRTUSlave.h>
#include <time.h>
#include <sys/time.h>

#include "consts/global_config.h"
#include "models/task_context.h"
#include "models/datastore.h"
#include "services/application.h"
#include "services/db.h"
#include "utils/sys_info.h"
#include "utils/time_utils.h"
#include "utils/watchdog.h"

static void IRAM_ATTR onTipISR(void *arg);
static void handlerTipWindows(SensorContext &sensorCtx);
static void handlerPersistTips(SensorContext &sensorCtx, bool force);
static void handlerWrites(uint16_t *regs, ModbusRTUSlave &mb, ModbusContext &mbCtx);
static void handlerReads(uint16_t *holdingRegisters,
                         SensorContext &sensorCtx,
                         NetworkingContext &networkCtx,
                         ModbusContext &mbCtx);
static void serviceModbus();

static SensorContext sensorCtx;
static ModbusContext mbCtx;
static MqttClient mqtt(GlobalConfig::BROKER_MQTT, GlobalConfig::PORT_MQTT);
static NetworkingContext networkCtx(mqtt);
static ModbusRTUSlave mb(mbSerial);
static uint16_t holdingRegisters[ModbusRegister::COUNT] = {};

void setup()
{
    LogSerial.begin(GlobalConfig::LOG_BAUD_RATE);
    LogSerial.printf("\n[INFO] Boot, reset reason %u (%s)\n",
                     SysInfo::resetReason(), ESP.getResetReason().c_str());

    Watchdog::begin(GlobalConfig::WDT_TIMEOUT_S);

    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);                     // only on during the OTA check
    setenv("TZ", GlobalConfig::TIMEZONE, 1); // localtime_r() -> local 00:00 for the daily reset
    tzset();

    DB::begin();
    mbCtx.slaveId = DB::getSlaveId(mbCtx.slaveId);
    mbCtx.baudRate = DB::getBaudRate(mbCtx.baudRate);

    TipSnapshot saved;
    if (DB::getTips(saved))
    {
        sensorCtx.restore(saved);
        LogSerial.printf("[INFO] Restored tips d=%u 12h=%u h=%u\n", saved.tipDay, saved.tipHalfDay, saved.tipHour);
    }

    mbSerial.begin(mbCtx.baudRate, SERIAL_8N1);
    mbSerial.pins(ModbusContext::PIN_TX, ModbusContext::PIN_RX);
    mb.configureHoldingRegisters(holdingRegisters, ModbusRegister::COUNT);
    mb.begin(mbCtx.slaveId, mbCtx.baudRate);
    LogSerial.printf("[INFO] Init modbus slave id %u @ %lu baud\n",
                     mbCtx.slaveId, (unsigned long)mbCtx.baudRate);

    // Tipping bucket reed switch to GND
    sensorCtx.startupMs = TimeUtils::uptimeMs(); // fallback window origin while the clock is not set
    handlerTipWindows(sensorCtx);                // initialise window keys
    pinMode(SensorContext::PIN_INT, INPUT_PULLUP);
    attachInterruptArg(digitalPinToInterrupt(SensorContext::PIN_INT), onTipISR, &sensorCtx, FALLING);

    handlerReads(holdingRegisters, sensorCtx, networkCtx, mbCtx);

    // Keep Modbus answering while the OTA check waits on the network, save counts before any restart
    Application::setIdleHook(serviceModbus);
    Application::setBeforeRestartHook([]()
                                      { handlerPersistTips(sensorCtx, true); });
}

void loop()
{
    Watchdog::feed();
    serviceModbus();
    Application::service(&networkCtx); // blocks a few seconds once a minute, Modbus is polled inside
    delay(1);
}

// Answer the master and refresh the register image every second
static void serviceModbus()
{
    if (mb.poll())
        handlerWrites(holdingRegisters, mb, mbCtx);

    static uint32_t lastRefresh = millis();
    if (millis() - lastRefresh >= 1000)
    {
        lastRefresh = millis();
        SysInfo::sample();
        handlerTipWindows(sensorCtx);
        handlerReads(holdingRegisters, sensorCtx, networkCtx, mbCtx);
        handlerPersistTips(sensorCtx, false);
    }
}

// Count one tip per debounced falling edge. Runs from IRAM: no Serial, delay or alloc.
// Nothing preempts an ISR on the ESP8266, no lock needed here.
static void IRAM_ATTR onTipISR(void *arg)
{
    SensorContext *ctx = static_cast<SensorContext *>(arg);
    const uint32_t now = millis();

    if (now - ctx->lastTipMs >= SensorContext::DEBOUNCE_MS)
    {
        ctx->lastTipMs = now;
        ctx->tipHour++;
        ctx->tipHalfDay++;
        ctx->tipDay++;
    }
}

/**
 * Zero each counter when its window changes.
 *
 * Clock windows are compared with the last clock windows, which survive a reboot (flash), so counts
 * restored after a crash are dropped if their day / half day / hour is over once the clock is known.
 * Uptime windows (clock not set yet) only compare with uptime windows. On the first window of a kind
 * there is nothing to compare with: the counts are kept.
 */
static void handlerTipWindows(SensorContext &sensorCtx)
{
    const time_t now = time(nullptr);
    const bool fromClock = now >= static_cast<time_t>(GlobalConfig::MIN_VALID_UNIX);

    WindowKeys keys;
    if (fromClock)
    {
        struct tm timeinfo;
        localtime_r(&now, &timeinfo);
        keys.day = (timeinfo.tm_year + 1900) * 1000 + timeinfo.tm_yday; // changes at local 00:00
        keys.halfDay = keys.day * 2 + timeinfo.tm_hour / 12;
        keys.hour = keys.day * 24 + timeinfo.tm_hour;
    }
    else
    {
        const uint64_t elapsed = TimeUtils::uptimeMs() - sensorCtx.startupMs;
        keys.day = static_cast<int32_t>(elapsed / SensorContext::DAY_MS);
        keys.halfDay = static_cast<int32_t>(elapsed / SensorContext::HALF_DAY_MS);
        keys.hour = static_cast<int32_t>(elapsed / SensorContext::HOUR_MS);
    }

    WindowKeys &last = fromClock ? sensorCtx.clockKeys : sensorCtx.uptimeKeys;
    if (last.valid())
    {
        noInterrupts();
        if (keys.day != last.day)
            sensorCtx.tipDay = 0;
        if (keys.halfDay != last.halfDay)
            sensorCtx.tipHalfDay = 0;
        if (keys.hour != last.hour)
            sensorCtx.tipHour = 0;
        interrupts();
    }
    last = keys;
}

// Save the counts to NVS when they changed, at most every TIP_SAVE_PERIOD (flash wear) unless forced
static void handlerPersistTips(SensorContext &sensorCtx, bool force)
{
    static TipSnapshot lastSaved;
    static bool hasSaved = false;
    static uint32_t lastSaveMs = 0;

    const TipSnapshot current = sensorCtx.snapshot();
    if (hasSaved && current == lastSaved)
        return;
    if (!force && hasSaved && millis() - lastSaveMs < GlobalConfig::TIP_SAVE_PERIOD)
        return;

    if (DB::saveTips(current))
    {
        lastSaved = current;
        hasSaved = true;
        lastSaveMs = millis();
    }
    else
        LogSerial.println("[ERROR] Failed to save tip counts");
}

// Update modbus registers value
static void handlerReads(
    uint16_t *holdingRegisters,
    SensorContext &sensorCtx,
    NetworkingContext &networkCtx,
    ModbusContext &mbCtx)
{
    noInterrupts();
    const SensorObject sensor{
        .tippingDay = sensorCtx.tipDay,
        .tippingHalfDay = sensorCtx.tipHalfDay,
        .tippingHour = sensorCtx.tipHour,
    };
    interrupts();

    // 0 tells the master the clock is not set
    const time_t now = time(nullptr);
    mbCtx.unixTime = now >= static_cast<time_t>(GlobalConfig::MIN_VALID_UNIX) ? static_cast<uint32_t>(now) : 0;

    ModbusSensorAgregate agregate(sensor);
    agregate.setUnixTime(mbCtx.unixTime);
    agregate.setSlaveId(mbCtx.slaveId);
    agregate.setBaud(mbCtx.baudRate);
    agregate.setRSSI(networkCtx.lastRssi); // WiFi is off between OTA checks: value of the last check
    agregate.toArray(holdingRegisters);    // Apply agregate data to holding regs
}

// Apply writes from the master to the (rw) registers. Invalid values are reverted.
static void handlerWrites(uint16_t *regs, ModbusRTUSlave &mb, ModbusContext &mbCtx)
{
    using namespace ModbusRegister;

    const uint32_t newUnix = BitMask::decodeU32(&regs[UNIX_TIME]);
    if (newUnix != mbCtx.unixTime)
    {
        if (newUnix >= GlobalConfig::MIN_VALID_UNIX)
        {
            const timeval tv = {.tv_sec = static_cast<time_t>(newUnix), .tv_usec = 0};
            settimeofday(&tv, nullptr);
            mbCtx.unixTime = newUnix;
            LogSerial.printf("[INFO] Clock set to %lu\n", (unsigned long)newUnix);
        }
        else
        {
            LogSerial.printf("[ERROR] Invalid unix time: %lu\n", (unsigned long)newUnix);
            BitMask::encodeU32(mbCtx.unixTime, &regs[UNIX_TIME]);
        }
    }

    // Slave id (valid modbus unit id: 1..247)
    if (regs[SLAVE_ID] != mbCtx.slaveId)
    {
        const uint16_t newId = regs[SLAVE_ID];
        if (newId >= 1 && newId <= 247)
        {
            LogSerial.printf("[INFO] Modbus slave id %u -> %u\n", mbCtx.slaveId, newId);
            mbCtx.slaveId = newId;
            if (!DB::saveSlaveId(mbCtx.slaveId))
                LogSerial.println("[ERROR] Failed to save slave id");
            mb.begin(mbCtx.slaveId, mbCtx.baudRate);
        }
        else
        {
            LogSerial.printf("[ERROR] Invalid slave id: %u\n", newId);
            regs[SLAVE_ID] = mbCtx.slaveId;
        }
    }

    // Baud code (0: 4800, 1: 9600, 2: 19200)
    if (regs[BAUD_RATE] != baudToCode(mbCtx.baudRate))
    {
        bool matched = false;
        for (uint16_t code = 0; code < BAUD_COUNT; code++)
        {
            if (regs[BAUD_RATE] != code)
                continue;

            LogSerial.printf("[INFO] Modbus baud %lu -> %lu\n",
                             (unsigned long)mbCtx.baudRate, (unsigned long)BAUD_TABLE[code]);
            mbCtx.baudRate = BAUD_TABLE[code];
            if (!DB::saveBaudRate(mbCtx.baudRate))
                LogSerial.println("[ERROR] Failed to save baud rate");
            mbSerial.flush(); // let the ack go out at the old baud first
            mbSerial.updateBaudRate(mbCtx.baudRate);
            mb.begin(mbCtx.slaveId, mbCtx.baudRate); // recompute frame timing
            matched = true;
            break;
        }

        if (!matched)
        {
            LogSerial.printf("[ERROR] Invalid baud code: %u\n", regs[BAUD_RATE]);
            regs[BAUD_RATE] = baudToCode(mbCtx.baudRate);
        }
    }

    // Restart
    if (regs[RESTART] == 1)
    {
        LogSerial.println("[INFO] Modbus restart requested");
        mbSerial.flush(); // let the ack go out before rebooting
        delay(100);
        Application::restartNow(); // saves the tip counts first
    }
    else if (regs[RESTART] != 0)
        regs[RESTART] = 0;
}
