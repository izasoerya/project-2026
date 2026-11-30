#if !defined(DEEP_SLEEP_KERNEL_H)
#define DEEP_SLEEP_KERNEL_H

#include <algorithm>
#include <esp_task_wdt.h>
#include "application.h"
#include "db.h"
#include "../models/task_context.h"

/**
 * Bottom / average / top of one sensor over a publish window, valid readings only.
 */
struct WindowStat
{
    float sum = 0;
    float bot = 0;
    float top = 0;
    uint16_t n = 0;

    void add(float value)
    {
        if (n == 0 || value < bot)
            bot = value;
        if (n == 0 || value > top)
            top = value;
        sum += value;
        n++;
    }

    float avg() const { return sum / n; }
};

/**
 * One loop() = one sample every DELAY_SAMPLING.
 * Every _samplesPerPublish samples: WiFi + MQTT up, listen /cmd /ota /ping, publish 3 /data rows
 * (bottom, average, top of the window), whatever the interval.
 * WiFi stays off between publishes.
 */
class FSMKernel
{
private:
    static const bool SLEEP_MODE = false;                                // Set true for sleep
    static const uint32_t DELAY_SAMPLING = GlobalConfig::DELAY_SAMPLING; // in ms
    static const uint32_t TIMEOUT_PUBLISH = 15000;                       // in ms
    static const uint32_t RETRY_BACKOFF_PUBLISH = 500;                   // in ms
    static const uint32_t CAL_STREAM_PERIOD = 3000;                      // in ms

    // State holder variable
    BatteryState _battState = BatteryState::UNKNOWN_BATTERY_STATE;
    volatile CalibrationMode _calState = CalibrationMode::CAL_UNKNOWN;

    // Task context
    SensorContext *_sensorCtx;
    NetworkingContext *_netCtx;
    CommandHooks _hooks;

    // Config, reloaded from DB after every publish window
    uint32_t _intervalPublish = GlobalConfig::DELAY_TX; // in ms
    uint16_t _samplesPerPublish = 1;                    // derived from _intervalPublish
    Profile _batteryProfile;

    // Window rows published in this order
    enum WindowRow : uint8_t
    {
        ROW_BOT = 0,
        ROW_AVG,
        ROW_TOP,
        ROW_COUNT
    };

    // Sample accumulation, only valid readings count
    uint16_t _sampleCount = 0;
    WindowStat _turbidity, _awlr, _accu, _panel;
    SensorObject _lastSample = {}; // window status = status of the latest sample

    void loadConfig()
    {
        uint32_t interval = DB::getInterval(GlobalConfig::DELAY_TX);
        if (interval < GlobalConfig::MIN_INTERVAL_TX) // e.g. saved by an older firmware
            interval = GlobalConfig::MIN_INTERVAL_TX;
        if (interval > GlobalConfig::MAX_INTERVAL_TX)
            interval = GlobalConfig::MAX_INTERVAL_TX;
        _intervalPublish = interval;

        const uint32_t samples = interval / DELAY_SAMPLING;
        _samplesPerPublish = samples < 1 ? 1 : samples;

        _batteryProfile = DB::getProfile(GlobalConfig::BATTERY_DANGER, GlobalConfig::BATTERY_WARNING);
        Serial.printf("[INFO] Publish interval: %lu ms (%u samples), battery danger<%.2f warning<%.2f\n",
                      (unsigned long)_intervalPublish, _samplesPerPublish,
                      _batteryProfile.getBottomSet(), _batteryProfile.getTopSet());
    }

    void resetSamples()
    {
        _sampleCount = 0;
        _turbidity = _awlr = _accu = _panel = WindowStat();
        _lastSample = {};
    }

    // Substituted (+-20%) values of a sensor in error are not counted
    static void add(WindowStat &stat, float value, int16_t status)
    {
        if (SensorStatus::isOk(status))
            stat.add(value);
    }

    void accumulate(const SensorObject &s)
    {
        _sampleCount++;
        _lastSample = s;
        add(_turbidity, s.turbidity, s.statusTurbidity);
        add(_awlr, s.awlr, s.statusAwlr);
        add(_accu, s.voltAccu, s.statusAccu);
        add(_panel, s.voltPanel, s.statusPanel);
    }

    /**
     * Bottom / average / top of one sensor into out[ROW_BOT..ROW_TOP].
     * Status OK: the window's valid readings. Error: three latest-valid +-20% values,
     * sorted so bottom <= average <= top still holds.
     */
    static void windowValues(const WindowStat &stat, int16_t status, float lastValid, float out[ROW_COUNT])
    {
        if (SensorStatus::isOk(status) && stat.n)
        {
            out[ROW_BOT] = stat.bot;
            out[ROW_AVG] = stat.avg();
            out[ROW_TOP] = stat.top;
            return;
        }
        for (uint8_t i = 0; i < ROW_COUNT; i++)
            out[i] = LastValid::jittered(lastValid);
        std::sort(out, out + ROW_COUNT);
    }

    // rows[ROW_BOT], rows[ROW_AVG], rows[ROW_TOP], statuses = latest sample
    void windowRows(SensorObject rows[ROW_COUNT]) const
    {
        const LastValid &last = LastValid::instance();
        float turbidity[ROW_COUNT], awlr[ROW_COUNT], accu[ROW_COUNT], panel[ROW_COUNT];
        windowValues(_turbidity, _lastSample.statusTurbidity, last.turbidity, turbidity);
        windowValues(_awlr, _lastSample.statusAwlr, last.awlr, awlr);
        windowValues(_accu, _lastSample.statusAccu, last.voltAccu, accu);
        windowValues(_panel, _lastSample.statusPanel, last.voltPanel, panel);

        for (uint8_t i = 0; i < ROW_COUNT; i++)
        {
            rows[i] = _lastSample;
            rows[i].turbidity = turbidity[i];
            rows[i].awlr = awlr[i];
            rows[i].voltAccu = accu[i];
            rows[i].voltPanel = panel[i];
        }
    }

    // A failed INA read is UNKNOWN, not DANGER: never suspend the station on a bad reading
    // (the substituted +-20% value must not drive the battery state)
    void updateBatteryState(const SensorObject &s)
    {
        const float voltage = s.voltAccu;
        if (!SensorStatus::isOk(s.statusAccu) || voltage <= 0)
            _battState = BatteryState::UNKNOWN_BATTERY_STATE;
        else if (voltage < _batteryProfile.getBottomSet())
            _battState = BatteryState::DANGER_STATE;
        else if (voltage < _batteryProfile.getTopSet())
            _battState = BatteryState::WARNING_STATE;
        else
            _battState = BatteryState::SAFE_STATE;
    }

    void publishWindow()
    {
        Serial.println("[INFO] ON Publish State");
        SensorObject rows[ROW_COUNT];
        windowRows(rows);

        // Rows go out in order bot, avg, top; a retry resumes at the first unsent row
        uint8_t sent = 0;
        const uint32_t attemptedTimestamp = millis();
        while (sent < ROW_COUNT &&
               millis() - attemptedTimestamp < TIMEOUT_PUBLISH)
        {
            esp_task_wdt_reset();
            if (!Application::connectToWiFiTask(_netCtx))
                esp_restart(); // Assume hang connecting to WiFi

            if (Application::connectToMqttTask(_netCtx, _hooks))
            {
                while (sent < ROW_COUNT)
                {
                    SensorLogAggregate row(rows[sent]);
                    if (!Application::publishMqttTask(_netCtx, row.toCSV(_netCtx->wifi.getRssi())))
                        break;
                    sent++;
                }
            }

            if (sent < ROW_COUNT)
                delay(RETRY_BACKOFF_PUBLISH); // Backoff before retrying
        }
        if (sent < ROW_COUNT)
            Serial.printf("[ERROR] Publish timed out, %u of %u rows of this window dropped\n",
                          (unsigned)(ROW_COUNT - sent), (unsigned)ROW_COUNT);

        esp_task_wdt_reset();
        Application::flushOutbox(_netCtx); // handles a disconnected client, restarts if requested
    }

    // Stream raw data to /stream until done-calibrate or CALIBRATION_TIMEOUT
    void runCalibration()
    {
        Serial.println("[INFO] ON Calibration State, streaming to /stream");
        const uint32_t started = millis();
        uint32_t lastStream = 0;
        while (_calState != CAL_UNKNOWN)
        {
            esp_task_wdt_reset();
            if (millis() - started > GlobalConfig::CALIBRATION_TIMEOUT)
            {
                Serial.println("[INFO] Calibration timed out, back to normal");
                _calState = CAL_UNKNOWN;
                break;
            }

            if (!_netCtx->mqtt.isConnected())
            {
                if (!Application::connectToWiFiTask(_netCtx))
                    esp_restart();
                if (!Application::connectToMqttTask(_netCtx, _hooks))
                {
                    delay(1000);
                    continue;
                }
            }

            _netCtx->mqtt.poll();
            Application::flushOutbox(_netCtx);

            // Same CSV as /data for every mode: the dashboard maps columns by position
            if (millis() - lastStream >= CAL_STREAM_PERIOD)
            {
                lastStream = millis();
                SensorLogAggregate stream(Application::samplingTask(_sensorCtx));
                _netCtx->mqtt.publish(GlobalConfig::SENSOR_STREAM_TOPIC,
                                      stream.toCSV(_netCtx->wifi.getRssi())); // QoS 0 is enough for /stream
            }
            delay(10);
        }
        resetSamples(); // window was interrupted, start a fresh one
    }

public:
    FSMKernel(SensorContext *sensorCtx, NetworkingContext *netCtx)
        : _sensorCtx(sensorCtx), _netCtx(netCtx)
    {
        _hooks.setCalibration = [this](CalibrationMode mode)
        { _calState = mode; };
        // _hooks.syncTime left unset: no slave clock on WTQ, sync_time is acked as unsupported
        loadConfig();
    }
    ~FSMKernel() {}

    void loop()
    {
        esp_task_wdt_reset();

        // Sub-kernel driver (Blocking), entered right after a publish window that got "calibrate"
        if (_calState != CAL_UNKNOWN)
            runCalibration();

        // === Sampling ===
        _netCtx->mqtt.close();
        _netCtx->wifi.disableWiFi();

        const SensorObject sensorData = Application::samplingTask(_sensorCtx);
        accumulate(sensorData);
        updateBatteryState(sensorData);

        // === Publish ===
        if (_sampleCount >= _samplesPerPublish)
        {
            if (_battState == BatteryState::DANGER_STATE)
                Serial.printf("[ERROR] Battery %.2f V below %.2f V, publish skipped to save power\n",
                              sensorData.voltAccu, _batteryProfile.getBottomSet());
            else
                publishWindow();

            loadConfig();
            resetSamples();
        }

        if (_calState != CAL_UNKNOWN)
            return; // go stream while MQTT is still up

        if (SLEEP_MODE)
            esp_light_sleep_start();
        else
            delay(DELAY_SAMPLING);
    }
};

#endif // DEEP_SLEEP_KERNEL_H
