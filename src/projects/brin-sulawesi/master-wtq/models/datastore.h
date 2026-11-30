#if !defined(SENSOR_DATASTORE_H)
#define SENSOR_DATASTORE_H

#pragma once

#include <Arduino.h>
#include <math.h>
#include "../consts/global_config.h"

/**
 * Sensor status codes, sent in the status_* CSV columns.
 *   STATUS_OK (1)       sensor working
 *   negative            error code: -Modbus error (e.g. -226 no response, -2 illegal address),
 *                       -999 turbidity sensor fault, -226 INA226 begin / I2C failure
 */
namespace SensorStatus
{
    constexpr int16_t OK = 1;
    constexpr int16_t TURBIDITY_FAULT = -999;                                    // slave reports sensor fault
    constexpr int16_t NO_RESPONSE = static_cast<int16_t>(GlobalConfig::SENSOR_ERROR); // -226

    inline bool isOk(int16_t status) { return status == OK; }
}

struct SensorObject
{
    float turbidity; // turbidity slave reg 1 (NTU x10)
    float awlr;      // AWLR reg 0x100
    float voltAccu;  // V
    float voltPanel; // V

    // Status per sensor, SensorStatus::OK or an error code. On error the value above is the
    // latest valid reading +-20% (see LastValid), or the error code if there was none yet.
    int16_t statusTurbidity;
    int16_t statusAwlr;
    int16_t statusAccu;
    int16_t statusPanel;

    // One status column for both INA226: the first failing one, else OK
    int16_t statusIna() const
    {
        if (!SensorStatus::isOk(statusAccu))
            return statusAccu;
        return statusPanel;
    }

    const char *toString() const
    {
        static char buffer[160];
        snprintf(buffer, sizeof(buffer),
                 "Turb: %.1f (%d) | Lvl: %.1f (%d) | VAccu: %.2f (%d) | VPanel: %.2f (%d)",
                 turbidity, statusTurbidity, awlr, statusAwlr,
                 voltAccu, statusAccu, voltPanel, statusPanel);
        return buffer;
    }
};

/**
 * Latest valid reading per sensor, used to fill in the value while a sensor is in error.
 * NAN = no valid reading since boot.
 */
struct LastValid
{
    float turbidity = NAN;
    float awlr = NAN;
    float voltAccu = NAN;
    float voltPanel = NAN;

    static LastValid &instance()
    {
        static LastValid last;
        return last;
    }

    // Latest valid reading with a random multiplier in [0.8, 1.2], or the error code if none yet
    static float jittered(float last)
    {
        if (isnan(last))
            return GlobalConfig::SENSOR_ERROR;
        const float unit = static_cast<float>(esp_random()) / static_cast<float>(UINT32_MAX); // 0..1
        return last * (0.8f + 0.4f * unit);
    }
};

/**
 * Payload for /data and /stream.
 *
 * CSV column order MUST match the active sensor order on the dashboard (docs/wtq-1.md, section 2):
 *   1 turbidity, 2 tinggi_muka_air, 3 v_accu, 4 v_panel, 5 profile, 6 rssi,
 *   7 free_heap, 8 min_free_heap, 9 largest_block_heap,
 *   10 status_turbidity, 11 status_awlr, 12 status_ina
 */
struct SensorLogAggregate
{
    SensorObject sensor;

    SensorLogAggregate(SensorObject s) : sensor(s) {}

    const char *toString(int8_t rssi)
    {
        static char buffer[256];
        snprintf(buffer, sizeof(buffer),
                 "%s | RSSI: %d | F_HEAP: %lu | MIN_F_HEAP: %lu | LARGEST_BLOCK: %lu",
                 sensor.toString(), rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap());
        return buffer;
    }

    const char *toCSV(int8_t rssi)
    {
        static char buffer[192];
        snprintf(buffer, sizeof(buffer),
                 "%.1f,%.1f,%.1f,%.1f,%d,%d,%lu,%lu,%lu,%d,%d,%d",
                 sensor.turbidity, sensor.awlr, sensor.voltAccu, sensor.voltPanel, 1, rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap(),
                 sensor.statusTurbidity, sensor.statusAwlr, sensor.statusIna());
        return buffer;
    }
};

#endif // SENSOR_DATASTORE_H
