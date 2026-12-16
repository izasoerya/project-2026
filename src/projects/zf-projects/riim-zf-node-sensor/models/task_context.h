#if !defined(TASK_CONTEXT_H)
#define TASK_CONTEXT_H

#include <Arduino.h>
#include <Adafruit_Sensor.h>
#include <DHT.h>
#include <DHT_U.h>

#include "transmitter/configs/wifi_module.h"
#include "../consts/global_definition.h"

struct SensorContext
{
    const uint8_t PIN_DHT = GlobalConfig::PIN_DHT;
    DHT_Unified dht;

    SensorContext() : dht(DHT_Unified(PIN_DHT, DHT11)) {}
};

struct NetworkContext
{
    const char *ssid = GlobalConfig::ssid;
    const char *password = GlobalConfig::password;
    const char *hostname = GlobalConfig::hostname;

    WiFiModule8266 inet;

    NetworkContext() : inet(WiFiModule8266(ssid, password, hostname)) {}
};

#endif // TASK_CONTEXT_H
