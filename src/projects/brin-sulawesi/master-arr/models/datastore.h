#if !defined(SENSOR_DATASTORE_H)
#define SENSOR_DATASTORE_H

#pragma once

#include <Arduino.h>
#include "../consts/global_config.h"

struct SensorObject
{
    float rainfall;  // mm since local 00:00 (slave TIP_DAY * MM_PER_TIP), SENSOR_ERROR-ish negative on failure
    float voltAccu;  // V, GlobalConfig::SENSOR_ERROR on failure
    float voltPanel; // V, GlobalConfig::SENSOR_ERROR on failure

    const char *toString() const
    {
        static char buffer[80];
        snprintf(buffer, sizeof(buffer),
                 "Rain: %.2f mm | VAccu: %.2f | VPanel: %.2f",
                 rainfall, voltAccu, voltPanel);
        return buffer;
    }
};

/**
 * Payload for /data and /stream.
 *
 * CSV column order MUST match the active sensor order on the dashboard
 * (docs/arr-1.md, section 2):
 *   1 latitude
 *   2 longitude
 *   3 curah_hujan        rain mm/day
 *   4 v_accu             accu voltage
 *   5 v_panel            solar panel (input) voltage
 *   6 rssi
 *   7 free_heap
 *   8 min_free_heap
 *   9 largest_block_heap
 */
struct SensorLogAggregate
{
    SensorObject sensor;

    SensorLogAggregate(SensorObject s) : sensor(s) {}

    const char *toString(int8_t rssi)
    {
        static char buffer[160];
        snprintf(buffer, sizeof(buffer),
                 "%s | RSSI: %d | F_HEAP: %lu | MIN_F_HEAP: %lu | LARGEST_BLOCK: %lu",
                 sensor.toString(), rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap());
        return buffer;
    }

    const char *toCSV(int8_t rssi)
    {
        static char buffer[128];
        snprintf(buffer, sizeof(buffer),
                 "%.7f,%.7f,%.2f,%.2f,%.2f,%d,%lu,%lu,%lu",
                 GlobalConfig::latitude, GlobalConfig::longitude,
                 sensor.rainfall, sensor.voltAccu, sensor.voltPanel, rssi,
                 (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
                 (unsigned long)ESP.getMaxAllocHeap());
        return buffer;
    }
};

#endif // SENSOR_DATASTORE_H
