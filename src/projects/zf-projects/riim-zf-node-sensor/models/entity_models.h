#if !defined(ENTITY_MODELS_H)
#define ENTITY_MODELS_H

#include <Arduino.h>
#include <ArduinoJson.h>

struct SensorEntity
{
    const char *deviceKey;
    float temperature;
    float humidity;
    int8_t rssi;

    JsonDocument toJsonDoc()
    {
        JsonDocument doc;
        doc["p_temperature"] = temperature;
        doc["p_humidity"] = humidity;
        doc["p_rssi"] = rssi;
        doc["p_key"] = deviceKey;
        return doc;
    }

    const char *toJsonStr()
    {
        JsonDocument json = toJsonDoc();
        static char buffer[256];
        serializeJson(json, buffer);
        return buffer;
    }
};

struct SystemEntity
{
    const char *deviceKey;
    uint32_t freeHeap;
    uint8_t heapFrag;
    uint32_t largestBlock;
    String lastResetReason;

    JsonDocument toJsonDoc()
    {
        JsonDocument doc;
        doc["p_key"] = deviceKey;
        doc["p_free_heap"] = freeHeap;
        doc["p_heap_fragmentation"] = heapFrag;
        doc["p_largest_block"] = largestBlock;
        doc["p_reset_reason"] = lastResetReason;
        return doc;
    }

    const char *toJsonStr()
    {
        JsonDocument json = toJsonDoc();
        static char buffer[256];
        serializeJson(json, buffer);
        return buffer;
    }
};

#endif // ENTITY_MODELS_H
