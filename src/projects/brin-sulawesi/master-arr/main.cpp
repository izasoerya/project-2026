#include <Arduino.h>
#include <Preferences.h>
#include <esp_task_wdt.h>

#include "consts/global_config.h"
#include "consts/slave_registers.h"
#include "sensor/configs/modbus_sensor.h"
#include "sensor/configs/ina226_sensor.h"
#include "models/profile.h"
#include "models/task_context.h"
#include "services/fsm_kernel.h"
#include "transmitter/configs/wifi_module.h"

// Switch this alias to MockINA226Sensor for hardware-independent testing.
using SelectedINA226Sensor = INA226Sensor;

void setup()
{
    // Restart if the main loop hangs for WDT_TIMEOUT_S (feeds are in the kernel and long waits)
    esp_task_wdt_init(GlobalConfig::WDT_TIMEOUT_S, true);
    esp_task_wdt_add(NULL);

    esp_sleep_enable_timer_wakeup(GlobalConfig::DELAY_SAMPLING * 1000ULL); // used only if SLEEP_MODE

    Serial.begin(115200);
    Serial.printf("[INFO] Boot, reset reason %d\n", (int)esp_reset_reason());

    static Modbustatics arrSensor(
        GlobalConfig::ARR_SLAVE_ID, "arr-1", GlobalConfig::mbSerial, ARRRegister::TIP_DAY, [](float v)
        { return v; }); // tip count, no filter
    static SelectedINA226Sensor inaAccuSensor(
        1, "Accu voltage & current",
        &Wire, GlobalConfig::INA226_ACCU_ADDRESS, INA226Measurement::BUS_VOLTAGE);
    static SelectedINA226Sensor inaSolarSensor(
        1, "Solar panel voltage & current",
        &Wire, GlobalConfig::INA226_SOLAR_ADDRESS, INA226Measurement::BUS_VOLTAGE);
    static SensorContext sensorCtx(arrSensor, inaAccuSensor, inaSolarSensor);
    GlobalConfig::mbSerial.begin(9600, SERIAL_8N1, sensorCtx.PIN_RX, sensorCtx.PIN_TX);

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
