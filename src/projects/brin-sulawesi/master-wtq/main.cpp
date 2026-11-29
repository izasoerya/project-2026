#include <Arduino.h>
#include <Preferences.h>
#include <esp_task_wdt.h>

#include "consts/global_config.h"
#include "consts/sensors.h"
#include "models/profile.h"
#include "models/task_context.h"
#include "services/fsm_kernel.h"
#include "transmitter/configs/wifi_module.h"

void setup()
{
    // Restart if the main loop hangs for WDT_TIMEOUT_S (feeds are in the kernel and long waits)
    esp_task_wdt_init(GlobalConfig::WDT_TIMEOUT_S, true);
    esp_task_wdt_add(NULL);

    esp_sleep_enable_timer_wakeup(GlobalConfig::DELAY_SAMPLING * 1000ULL); // used only if SLEEP_MODE

    Serial.begin(115200);
    Serial.printf("[INFO] Boot, reset reason %d\n", (int)esp_reset_reason());
    GlobalConfig::mbSerial.begin(9600, SERIAL_8N1, 20, 21);
    static Modbustatics *turbSensor = nullptr;
    static Modbustatics *awlrSensor = nullptr;
    static INA226SensorInterface *inaAccuSensor = nullptr;
    static INA226SensorInterface *inaSolarSensor = nullptr;
    for (uint8_t i = 0; i < DEVICE_COUNT; i++)
    {
        if ((turb_list[i].getId() - 10) == DEVICE_ID) // Turbidity id start from 11
            turbSensor = &turb_list[i];
        if (awlr_list[i].getId() == DEVICE_ID) // AWLR id start from 1
            awlrSensor = &awlr_list[i];
        if (ina_accu_list[i].getId() == DEVICE_ID) // INA id start from 1
            inaAccuSensor = &ina_accu_list[i];
        if (ina_solar_list[i].getId() == DEVICE_ID) // INA id start from 1
            inaSolarSensor = &ina_solar_list[i];
    }
    static SensorContext sensorCtx(*turbSensor, *awlrSensor, *inaAccuSensor, *inaSolarSensor);

    static WiFiModule inet(
        GlobalConfig::ssid, GlobalConfig::password, GlobalConfig::hostname,
        wifi_power_t::WIFI_POWER_8_5dBm);
    static MQTTWebsocketSecure mqtt(GlobalConfig::BROKER_MQTT, GlobalConfig::PORT_MQTT);
    static NetworkingContext networkCtx(inet, mqtt);

    static FSMKernel kernel(&sensorCtx, &networkCtx);
    while (1)
        kernel.loop();
}

void loop() {}