#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266mDNS.h>
#include <WebSerial.h>
#include <ElegantOTA.h>
#include <ESPAsyncWebServer.h>

#include "models/task_context.h"
#include "models/entity_models.h"
#include "transmitter/configs/wifi_module.h"

void setup()
{
    Serial.begin(115200);

    SensorContext sensorCtx;
    sensorCtx.dht.begin();
    NetworkContext networkCtx;
    if (networkCtx.inet.begin())
    {
        const char *localIP = networkCtx.inet.localIP();
        Serial.println(localIP);
        networkCtx.inet.setupMDNS();
    }
    else
        ESP.restart();

    AsyncWebServer server(80);
    ElegantOTA.setAutoReboot(true);
    ElegantOTA.begin(&server);
    WebSerial.begin(&server);
    server.begin();

    while (1)
    {
        WebSerial.loop();
        ElegantOTA.loop();
        MDNS.update();

        static uint32_t sensorPublish = millis();
        if (millis() - sensorPublish > 2 * 60000) // 2 minute
        {
            sensorPublish = millis();

            sensors_event_t tempEvent, humEvent;
            sensorCtx.dht.temperature().getEvent(&tempEvent);
            sensorCtx.dht.humidity().getEvent(&humEvent);
            if (!isnan(tempEvent.temperature) && !isnan(humEvent.relative_humidity))
            {
                SensorEntity sensorData{
                    .deviceKey = GlobalConfig::deviceKey,
                    .temperature = tempEvent.temperature,
                    .humidity = humEvent.relative_humidity,
                    .rssi = networkCtx.inet.getRssi()};
                WebSerial.printf("Sensor Data: %s\n", sensorData.toJsonStr());
                int16_t res = networkCtx.inet.sendSupabase(
                    GlobalConfig::supaUrl, GlobalConfig::supaPubKey, GlobalConfig::tableSensor,
                    sensorData.toJsonStr());
                if (res == HTTP_CODE_OK || res == HTTP_CODE_CREATED || res == HTTP_CODE_NO_CONTENT)
                    WebSerial.printf("Code: %d, data: %s\n", res, sensorData.toJsonStr());
                else
                    WebSerial.printf("Error Code: %d\n", res);
            }
            else
                WebSerial.println("Error Reading DHT");
        }

        static uint32_t systemLogPublish = millis();
        if (millis() - systemLogPublish > 60 * 60000) // 60 minute
        {
            systemLogPublish = millis();

            SystemEntity systemData{
                .deviceKey = GlobalConfig::deviceKey,
                .freeHeap = ESP.getFreeHeap(),
                .heapFrag = ESP.getHeapFragmentation(),
                .largestBlock = ESP.getMaxFreeBlockSize(),
                .lastResetReason = ESP.getResetReason()};
            WebSerial.printf("System Data: %s\n", systemData.toJsonStr());
            int16_t res = networkCtx.inet.sendSupabase(
                GlobalConfig::supaUrl, GlobalConfig::supaPubKey, GlobalConfig::tableSystemLog,
                systemData.toJsonStr());
            if (res == HTTP_CODE_OK || res == HTTP_CODE_CREATED || res == HTTP_CODE_NO_CONTENT)
                WebSerial.printf("Code: %d, data: %s\n", res, systemData.toJsonStr());
            else
                WebSerial.printf("Error Code: %d\n", res);
        }

        yield(); // yield for wifi stack and wdt
    }
}

void loop() {}