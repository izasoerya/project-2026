#if !defined(CONFIG_H)
#define CONFIG_H

#include <Arduino.h>

#ifndef DEVICE_SLAVE_ID
#define DEVICE_SLAVE_ID 1
#endif

// Server side, see docs/Node-ARR-2-jalur-telemetri.md (station registered with MQTT)
#define SLAVE_ARR_STATION "Node-ARR-2" // topic name and MQTT client id

// MQTT credentials (docs section 5)
#define SLAVE_ARR_USERNAME_MQTT "device_node_arr_2"
#define SLAVE_ARR_PASSWORD_MQTT "50ddf40a02c329805de2701ecc0a2361ba0d7995498a483e"

// CSV columns 1-2 (docs section 2), fixed station position
#define SLAVE_ARR_LATITUDE -7.8367746
#define SLAVE_ARR_LONGITUDE 110.3421102

/**
 * ESP-12F (ESP8266) wiring
 *  - Modbus RS485 on UART0 swapped: RX GPIO13 (D7), TX GPIO15 (D8). GPIO15 needs its
 *    boot pull-down (10k to GND), most ESP-12F boards have it.
 *  - Logs on UART1 TX only: GPIO2 (D4), 115200. GPIO1/3 (USB) stay silent after boot,
 *    so nothing but Modbus frames ever goes out on the bus.
 *  - Tipping bucket reed switch from GPIO4 (D2) to GND.
 */
HardwareSerial &mbSerial = Serial;
HardwareSerial &LogSerial = Serial1;

namespace GlobalConfig
{
    constexpr const char *ssid = "Subhanallah";
    constexpr const char *password = "muhammadnabiyullah";
    constexpr const char *hostname = SLAVE_ARR_STATION; // WiFi hostname, also the MQTT client id
    constexpr const char *BROKER_MQTT = "monitoring.pantaudas.cloud";
    constexpr uint16_t PORT_MQTT = 443;

    constexpr bool CSV_WITH_LOCATION = true; // latitude, longitude are columns 1-2 on Node-ARR-2
    constexpr double LATITUDE = SLAVE_ARR_LATITUDE;
    constexpr double LONGITUDE = SLAVE_ARR_LONGITUDE;

    // MQTT (docs section 5)
    constexpr const char *USERNAME_MQTT = SLAVE_ARR_USERNAME_MQTT;
    constexpr const char *PASSWORD_MQTT = SLAVE_ARR_PASSWORD_MQTT;
    constexpr const char *SENSOR_TOPIC = "devices/" SLAVE_ARR_STATION "/data";
    constexpr const char *CMD_TOPIC = "devices/" SLAVE_ARR_STATION "/cmd";
    constexpr const char *CMD_RESPONSE_TOPIC = "devices/" SLAVE_ARR_STATION "/cmd/ack";
    constexpr const char *OTA_TOPIC = "devices/" SLAVE_ARR_STATION "/ota";
    constexpr const char *OTA_RESPONSE_TOPIC = "devices/" SLAVE_ARR_STATION "/ota/status";
    constexpr const char *PING_TOPIC = "devices/" SLAVE_ARR_STATION "/ping";
    constexpr const char *PING_RESPONSE_TOPIC = "devices/" SLAVE_ARR_STATION "/pong";

    constexpr uint32_t OTA_CHECK_INTERVAL = 60UL * 1000UL; // connect, check /ota /ping /cmd and publish /data every minute, in ms
    constexpr uint32_t WIFI_TIMEOUT = 20UL * 1000UL;       // skip the OTA check after this, in ms
    constexpr uint32_t WDT_TIMEOUT_S = 60;                 // software watchdog, in s
    constexpr uint8_t QOS_DATA = 1;                        // /data and replies (/pong, /cmd/ack, /ota/status)
    constexpr uint8_t QOS_SUBSCRIBE = 1;                   // QoS 1 so retained /ota /ping /cmd are delivered
    constexpr uint32_t TIP_SAVE_PERIOD = 10UL * 1000UL;    // min time between tip count flash writes, in ms

    constexpr uint8_t SLAVE_ID = DEVICE_SLAVE_ID;
    constexpr uint32_t MODBUS_BAUD_RATE = 9600;
    constexpr const uint16_t MAX_REGISTER_MODBUS = 16; // register count (0..15), see ModbusRegister
    constexpr uint32_t LOG_BAUD_RATE = 115200;

    // Clock (set by the master through the UNIX_TIME registers)
    constexpr const char *TIMEZONE = "WITA-8";        // POSIX TZ, UTC+8 (Sulawesi)
    constexpr uint32_t MIN_VALID_UNIX = 1704067200UL; // 2024-01-01 00:00 UTC, older = clock not set
}

#endif // CONFIG_H
