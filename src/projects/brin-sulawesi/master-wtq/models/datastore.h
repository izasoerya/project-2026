#if !defined(SENSOR_DATASTORE_H)
#define SENSOR_DATASTORE_H

#pragma once

#include <Arduino.h>
#include "../consts/global_config.h"

struct SensorObject
{
    float turbidity; // turbidity slave reg 1 (NTU x10), negative = modbus error / -999 sensor fault
    float awlr;      // AWLR reg 0x100, negative = modbus error
    float voltAccu;  // V, GlobalConfig::SENSOR_ERROR on failure
    float voltPanel; // V, GlobalConfig::SENSOR_ERROR on failure

    const char *toString() const
    {
        static char buffer[96];
        snprintf(buffer, sizeof(buffer),
                 "Turb: %.1f | Lvl: %.1f | VAccu: %.2f | VPanel: %.2f",
                 turbidity, awlr, voltAccu, voltPanel);
        return buffer;
    }
};

/**
 * Payload for /data and /stream.
 *
 * CSV column order MUST match the active sensor order on the dashboard (docs/wtq-1.md, section 2):
 *   1 latitude, 2 longitude, 3 turbidity, 4 tinggi_muka_air, 5 v_accu, 6 v_panel,
 *   7 profile, 8 rssi, 9 free_heap, 10 min_free_heap, 11 largest_block_heap
 */
struct SensorLogAggregate
{
    SensorObject sensor;

    SensorLogAggregate(SensorObject s) : sensor(s) {}

    const char *toString(int8_t rssi)
    {
        static char buffer[192];
        snprintf(buffer, sizeof(buffer),
                 "%s | RSSI: %d | F_HEAP: %lu | MIN_F_HEAP: %lu | LARGEST_BLOCK: %lu",
                 sensor.toString(), rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap());
        return buffer;
    }

    const char *toCSV(int8_t rssi)
    {
        static char buffer[160];
        snprintf(buffer, sizeof(buffer),
                 "%.6f,%.6f,%.1f,%.1f,%.1f,%.1f,%d,%d,%lu,%lu,%lu",
                 GlobalConfig::LATITUDE, GlobalConfig::LONGITUDE,
                 sensor.turbidity, sensor.awlr, sensor.voltAccu, sensor.voltPanel, 1, rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap());
        return buffer;
    }
};

#endif // SENSOR_DATASTORE_H
