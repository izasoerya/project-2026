#if !defined(CONFIG_H)
#define CONFIG_H

#include <Arduino.h>

#ifndef DEVICE_ID
#define DEVICE_ID 1
#endif

#if DEVICE_ID < 1 || DEVICE_ID > 4
#error "DEVICE_ID must be between 1 and 4 for ARR"
#endif

#if DEVICE_ID == 1
#define ARR_DELAY_SAMPLING 10000
#define ARR_DELAY_TX 60000
#define ARR_LATITUDE -7.8367746
#define ARR_LONGITUDE 110.3421102
#define ARR_SSID "Subhanallah"
#define ARR_WIFI_PASSWORD "muhammadnabiyullah"
#define ARR_HOSTNAME "BRIN-ARR-DL-1"
#define ARR_USERNAME_MQTT "device_brin_sulawesi_arr"
#define ARR_PASSWORD_MQTT "4fc2ec90f50e065c0761055c6a7e15caaf87616a896b4292"
#define ARR_SENSOR_TOPIC "devices/BRIN-Sulawesi-ARR/data"
#define ARR_SENSOR_STREAM_TOPIC "devices/BRIN-Sulawesi-ARR/stream"
#define ARR_CMD_TOPIC "devices/BRIN-Sulawesi-ARR/cmd"
#define ARR_CMD_RESPONSE_TOPIC "devices/BRIN-Sulawesi-ARR/cmd/ack"
#define ARR_OTA_TOPIC "devices/BRIN-Sulawesi-ARR/ota"
#define ARR_OTA_RESPONSE_TOPIC "devices/BRIN-Sulawesi-ARR/ota/status"
#define ARR_PING_TOPIC "devices/BRIN-Sulawesi-ARR/ping"
#define ARR_PING_RESPONSE_TOPIC "devices/BRIN-Sulawesi-ARR/pong"
#elif DEVICE_ID == 2
#define ARR_DELAY_SAMPLING 0
#define ARR_DELAY_TX 0
#define ARR_LATITUDE 0.0
#define ARR_LONGITUDE 0.0
#define ARR_SSID "TODO_DEVICE_2_SSID"
#define ARR_WIFI_PASSWORD "TODO_DEVICE_2_WIFI_PASSWORD"
#define ARR_HOSTNAME "TODO_DEVICE_2_HOSTNAME"
#define ARR_USERNAME_MQTT "TODO_DEVICE_2_USERNAME"
#define ARR_PASSWORD_MQTT "TODO_DEVICE_2_PASSWORD"
#define ARR_SENSOR_TOPIC "TODO_DEVICE_2_SENSOR_TOPIC"
#define ARR_SENSOR_STREAM_TOPIC "TODO_DEVICE_2_SENSOR_STREAM_TOPIC"
#define ARR_CMD_TOPIC "TODO_DEVICE_2_CMD_TOPIC"
#define ARR_CMD_RESPONSE_TOPIC "TODO_DEVICE_2_CMD_RESPONSE_TOPIC"
#define ARR_OTA_TOPIC "TODO_DEVICE_2_OTA_TOPIC"
#define ARR_OTA_RESPONSE_TOPIC "TODO_DEVICE_2_OTA_RESPONSE_TOPIC"
#define ARR_PING_TOPIC "TODO_DEVICE_2_PING_TOPIC"
#define ARR_PING_RESPONSE_TOPIC "TODO_DEVICE_2_PING_RESPONSE_TOPIC"
#error "Fill in the ARR DEVICE_ID 2 configuration placeholders before building"
#elif DEVICE_ID == 3
#define ARR_DELAY_SAMPLING 0
#define ARR_DELAY_TX 0
#define ARR_LATITUDE 0.0
#define ARR_LONGITUDE 0.0
#define ARR_SSID "TODO_DEVICE_3_SSID"
#define ARR_WIFI_PASSWORD "TODO_DEVICE_3_WIFI_PASSWORD"
#define ARR_HOSTNAME "TODO_DEVICE_3_HOSTNAME"
#define ARR_USERNAME_MQTT "TODO_DEVICE_3_USERNAME"
#define ARR_PASSWORD_MQTT "TODO_DEVICE_3_PASSWORD"
#define ARR_SENSOR_TOPIC "TODO_DEVICE_3_SENSOR_TOPIC"
#define ARR_SENSOR_STREAM_TOPIC "TODO_DEVICE_3_SENSOR_STREAM_TOPIC"
#define ARR_CMD_TOPIC "TODO_DEVICE_3_CMD_TOPIC"
#define ARR_CMD_RESPONSE_TOPIC "TODO_DEVICE_3_CMD_RESPONSE_TOPIC"
#define ARR_OTA_TOPIC "TODO_DEVICE_3_OTA_TOPIC"
#define ARR_OTA_RESPONSE_TOPIC "TODO_DEVICE_3_OTA_RESPONSE_TOPIC"
#define ARR_PING_TOPIC "TODO_DEVICE_3_PING_TOPIC"
#define ARR_PING_RESPONSE_TOPIC "TODO_DEVICE_3_PING_RESPONSE_TOPIC"
#error "Fill in the ARR DEVICE_ID 3 configuration placeholders before building"
#elif DEVICE_ID == 4
#define ARR_DELAY_SAMPLING 0
#define ARR_DELAY_TX 0
#define ARR_LATITUDE 0.0
#define ARR_LONGITUDE 0.0
#define ARR_SSID "TODO_DEVICE_4_SSID"
#define ARR_WIFI_PASSWORD "TODO_DEVICE_4_WIFI_PASSWORD"
#define ARR_HOSTNAME "TODO_DEVICE_4_HOSTNAME"
#define ARR_USERNAME_MQTT "TODO_DEVICE_4_USERNAME"
#define ARR_PASSWORD_MQTT "TODO_DEVICE_4_PASSWORD"
#define ARR_SENSOR_TOPIC "TODO_DEVICE_4_SENSOR_TOPIC"
#define ARR_SENSOR_STREAM_TOPIC "TODO_DEVICE_4_SENSOR_STREAM_TOPIC"
#define ARR_CMD_TOPIC "TODO_DEVICE_4_CMD_TOPIC"
#define ARR_CMD_RESPONSE_TOPIC "TODO_DEVICE_4_CMD_RESPONSE_TOPIC"
#define ARR_OTA_TOPIC "TODO_DEVICE_4_OTA_TOPIC"
#define ARR_OTA_RESPONSE_TOPIC "TODO_DEVICE_4_OTA_RESPONSE_TOPIC"
#define ARR_PING_TOPIC "TODO_DEVICE_4_PING_TOPIC"
#define ARR_PING_RESPONSE_TOPIC "TODO_DEVICE_4_PING_RESPONSE_TOPIC"
#error "Fill in the ARR DEVICE_ID 4 configuration placeholders before building"
#endif

namespace GlobalConfig
{
    constexpr float BATTERY_DANGER = 11.5f;
    constexpr float BATTERY_WARNING = 11.8f;
    constexpr const char *BROKER_MQTT = "monitoring.pantaudas.cloud";
    constexpr uint16_t PORT_MQTT = 443;
    constexpr HardwareSerial &mbSerial = Serial1;
    // Same on every station: one ARR slave per bus
    constexpr uint8_t ARR_SLAVE_ID = 1;

    // INA226 addresses: accu at the factory default (A0 = A1 = GND), solar A0 = VCC
    constexpr uint8_t INA226_ACCU_ADDRESS = 0x40;
    constexpr uint8_t INA226_SOLAR_ADDRESS = 0x41;

    constexpr const char *NTP_SERVER_1 = "pool.ntp.org";
    constexpr const char *NTP_SERVER_2 = "time.google.com";
    constexpr uint32_t NTP_TIMEOUT = 5000;            // in ms
    constexpr uint32_t MIN_VALID_UNIX = 1704067200UL; // 2024-01-01 00:00 UTC, older = clock not set

    constexpr float MM_PER_TIP = 0.2f;

    constexpr uint32_t WDT_TIMEOUT_S = 60;                         // task watchdog, in s
    constexpr uint32_t MAX_INTERVAL_TX = 30UL * 60UL * 1000UL;     // max publish interval (30 min), in ms
    constexpr uint32_t CALIBRATION_TIMEOUT = 15UL * 60UL * 1000UL; // leave calibration mode after 15 min, in ms
    constexpr uint8_t QOS_DATA = 1;                                // see docs/arr-1.md
    constexpr uint8_t QOS_SUBSCRIBE = 1;                           // QoS 1 so retained /cmd /ota /ping are delivered
    constexpr float SENSOR_ERROR = -0xE2;                          // value sent when a sensor can't be read

    constexpr uint32_t DELAY_SAMPLING = ARR_DELAY_SAMPLING;
    constexpr uint32_t DELAY_TX = ARR_DELAY_TX;
    constexpr float latitude = ARR_LATITUDE;
    constexpr float longitude = ARR_LONGITUDE;
    constexpr const char *ssid = ARR_SSID;
    constexpr const char *password = ARR_WIFI_PASSWORD;
    constexpr const char *hostname = ARR_HOSTNAME;

    constexpr const char *USERNAME_MQTT = ARR_USERNAME_MQTT;
    constexpr const char *PASSWORD_MQTT = ARR_PASSWORD_MQTT;
    constexpr const char *SENSOR_TOPIC = ARR_SENSOR_TOPIC;
    constexpr const char *SENSOR_STREAM_TOPIC = ARR_SENSOR_STREAM_TOPIC;
    constexpr const char *CMD_TOPIC = ARR_CMD_TOPIC;
    constexpr const char *CMD_RESPONSE_TOPIC = ARR_CMD_RESPONSE_TOPIC;
    constexpr const char *OTA_TOPIC = ARR_OTA_TOPIC;
    constexpr const char *OTA_RESPONSE_TOPIC = ARR_OTA_RESPONSE_TOPIC;
    constexpr const char *PING_TOPIC = ARR_PING_TOPIC;
    constexpr const char *PING_RESPONSE_TOPIC = ARR_PING_RESPONSE_TOPIC;
}

#endif // CONFIG_H
