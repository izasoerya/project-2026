#include <Arduino.h>
#include <Preferences.h>
#include <esp_task_wdt.h>

#include "consts/global_config.h"
#include "consts/slave_registers.h"
#include "sensor/configs/modbus_sensor.h"
#include "sensor/configs/ina226_sensor.h"
#include "sensor/filters/moving_average.h"
#include "models/profile.h"
#include "models/task_context.h"
#include "services/fsm_kernel.h"
#include "transmitter/configs/wifi_module.h"

// Switch this alias to MockINA226Sensor for hardware-independent testing.
using SelectedINA226Sensor = INA226Sensor;

void setup()
{
    esp_task_wdt_init(GlobalConfig::WDT_TIMEOUT_S, true);
    esp_task_wdt_add(NULL);
    esp_sleep_enable_timer_wakeup(GlobalConfig::DELAY_SAMPLING * 1000ULL); // used only if SLEEP_MODE

    Serial.begin(115200);
    Serial.printf("[INFO] Boot, reset reason %d\n", (int)esp_reset_reason());
    GlobalConfig::mbSerial.begin(9600, SERIAL_8N1, 20, 21);

    static Modbustatics awlrSensor(
        GlobalConfig::AWLR_SLAVE_ID, "awlr-1", GlobalConfig::mbSerial, AWLRRegister::DISTANCE_PROCESSED, [](float v)
        {
            static MovingAverageFilter mvFilter(20);
            mvFilter.filter(v); // filters v in place
            return v; });
    static Modbustatics turbSensor(
        GlobalConfig::TURBIDITY_SLAVE_ID, "turb-ln-1", GlobalConfig::mbSerial, TurbidityRegister::NTU_DFROBOT, [](float v)
        {
            static MovingAverageFilter mvFilter(20);
            mvFilter.filter(v); // filters v in place
            return v; });
    static SelectedINA226Sensor inaAccuSensor(
        1, "Accu voltage & current",
        &Wire, GlobalConfig::INA226_ACCU_ADDRESS, INA226Measurement::BUS_VOLTAGE);
    static SelectedINA226Sensor inaSolarSensor(
        1, "Solar panel voltage & current",
        &Wire, GlobalConfig::INA226_SOLAR_ADDRESS, INA226Measurement::BUS_VOLTAGE);
    static SensorContext sensorCtx(turbSensor, awlrSensor, inaAccuSensor, inaSolarSensor);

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