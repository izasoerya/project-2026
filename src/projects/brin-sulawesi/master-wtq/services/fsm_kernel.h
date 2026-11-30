#if !defined(DEEP_SLEEP_KERNEL_H)
#define DEEP_SLEEP_KERNEL_H

#include <esp_task_wdt.h>
#include "application.h"
#include "db.h"
#include "../models/task_context.h"

/**
 * One loop() = one sample every DELAY_SAMPLING.
 * Every _samplesPerPublish samples: WiFi + MQTT up, listen /cmd /ota /ping, publish /data.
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

    // Sample accumulation, only valid readings are averaged
    uint16_t _sampleCount = 0;
    float _sumTurbidity = 0, _sumAwlr = 0, _sumAccu = 0, _sumPanel = 0;
    uint16_t _nTurbidity = 0, _nAwlr = 0, _nAccu = 0, _nPanel = 0;
    SensorObject _lastSample = {}; // window status = status of the latest sample

    void loadConfig()
    {
        uint32_t interval = DB::getInterval(GlobalConfig::DELAY_TX);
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
        _sumTurbidity = _sumAwlr = _sumAccu = _sumPanel = 0;
        _nTurbidity = _nAwlr = _nAccu = _nPanel = 0;
        _lastSample = {};
    }

    // Substituted (+-20%) values of a sensor in error are not averaged
    static void add(float value, int16_t status, float &sum, uint16_t &n)
    {
        if (!SensorStatus::isOk(status))
            return;
        sum += value;
        n++;
    }

    // Status OK: mean of the window's valid readings. Error: latest valid reading +-20%
    static float windowValue(int16_t status, float sum, uint16_t n, float lastValid)
    {
        if (SensorStatus::isOk(status) && n)
            return sum / n;
        return LastValid::jittered(lastValid);
    }

    void accumulate(const SensorObject &s)
    {
        _sampleCount++;
        _lastSample = s;
        add(s.turbidity, s.statusTurbidity, _sumTurbidity, _nTurbidity);
        add(s.awlr, s.statusAwlr, _sumAwlr, _nAwlr);
        add(s.voltAccu, s.statusAccu, _sumAccu, _nAccu);
        add(s.voltPanel, s.statusPanel, _sumPanel, _nPanel);
    }

    SensorObject average() const
    {
        const LastValid &last = LastValid::instance();
        SensorObject avg = _lastSample; // statuses
        avg.turbidity = windowValue(avg.statusTurbidity, _sumTurbidity, _nTurbidity, last.turbidity);
        avg.awlr = windowValue(avg.statusAwlr, _sumAwlr, _nAwlr, last.awlr);
        avg.voltAccu = windowValue(avg.statusAccu, _sumAccu, _nAccu, last.voltAccu);
        avg.voltPanel = windowValue(avg.statusPanel, _sumPanel, _nPanel, last.voltPanel);
        return avg;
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
        const SensorObject averagedSensor = average();

        bool isPublishSuccess = false;
        const uint32_t attemptedTimestamp = millis();
        while (!isPublishSuccess &&
               millis() - attemptedTimestamp < TIMEOUT_PUBLISH)
        {
            esp_task_wdt_reset();
            if (!Application::connectToWiFiTask(_netCtx))
                esp_restart(); // Assume hang connecting to WiFi

            if (Application::connectToMqttTask(_netCtx, _hooks))
            {
                SensorLogAggregate agregateData(averagedSensor);
                isPublishSuccess = Application::publishMqttTask(
                    _netCtx, agregateData.toCSV(_netCtx->wifi.getRssi()));
            }

            if (!isPublishSuccess)
                delay(RETRY_BACKOFF_PUBLISH); // Backoff before retrying
        }
        if (!isPublishSuccess)
            Serial.println("[ERROR] Publish timed out, data for this window dropped");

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
