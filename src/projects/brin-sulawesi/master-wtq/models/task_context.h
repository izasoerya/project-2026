#if !defined(SHARED_MODBUS_OBJECT_H)
#define SHARED_MODBUS_OBJECT_H

#include <sensor/configs/modbus_sensor.h>
#include "sensor/configs/ina226_sensor.h"
#include "../services/appstate_parser.h"
#include "../models/profile.h"
#include "transmitter/configs/mqtt_module.h"
#include "transmitter/configs/wifi_module.h"

struct SensorContext
{
    const uint8_t PIN_RX = 20; // Modbus UART1 RX (RS485 RO), same as the tester
    const uint8_t PIN_TX = 21; // Modbus UART1 TX (RS485 DI), same as the tester
    const uint8_t PIN_SDA = 8;
    const uint8_t PIN_SCL = 9;

    ModbustaticsInterface &turbidity;
    ModbustaticsInterface &awlr;
    INA226SensorInterface &accuINA;
    INA226SensorInterface &solarINA;

    SensorContext(ModbustaticsInterface &t, ModbustaticsInterface &l, INA226SensorInterface &accu, INA226SensorInterface &solar)
        : turbidity(t), awlr(l), accuINA(accu), solarINA(solar) {}
};

struct NetworkingContext
{
    const char *ssid = GlobalConfig::ssid;
    const char *password = GlobalConfig::password;
    const char *hostname = GlobalConfig::hostname;

    const char *usernameMQTT = GlobalConfig::USERNAME_MQTT;
    const char *passwordMQTT = GlobalConfig::PASSWORD_MQTT;
    const char *clientIdMQTT = GlobalConfig::hostname; // client id == hostname

    WiFiModule &wifi;
    BaseMQTT &mqtt;

    NetworkingContext(WiFiModule &w, BaseMQTT &m) : wifi(w), mqtt(m) {}
};

#endif // SHARED_MODBUS_OBJECT_H