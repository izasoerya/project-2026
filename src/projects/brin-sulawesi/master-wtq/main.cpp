#include <Arduino.h>
#include <esp_task_wdt.h>
#include "consts/global_config.h"
#include "consts/slave_registers.h"
#include "sensor/configs/modbus_sensor.h"
#include "sensor/configs/ina226_sensor.h"
#include "sensor/filters/moving_average.h"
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

    static Modbustatics awlrSensor(
        GlobalConfig::AWLR_SLAVE_ID, "Water Level Sensor",
        GlobalConfig::mbSerial, AWLRRegister::DISTANCE_PROCESSED, [](float v)
        {
            static MovingAverageFilter mvFilter(20);
            mvFilter.filter(v); // filters v in place
            return v; });
    static Modbustatics turbSensor(
        GlobalConfig::TURBIDITY_SLAVE_ID, "Turbidity Sensor",
        GlobalConfig::mbSerial, TurbidityRegister::NTU_DFROBOT, [](float v)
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

// ---- Modbus RTU master tester: FC03 read holding registers 0..2 from slaves 1 and 2, 9600 8N1 ----
// Every PERIOD_MS polls each slave in turn, hex-dumps TX / RX with the reply delay, checks the CRC
// and decodes the register values (or the exception code).
// RS485 module switches direction by itself (no DE/RE pin).
// #include <Arduino.h>

// static constexpr uint8_t SLAVE_IDS[] = {1, 2};
// static constexpr uint32_t INTER_SLAVE_MS = 50; // bus idle between two slaves
// static constexpr uint16_t START_REG = 0;       // registers 0, 1, 2
// static constexpr uint8_t REG_COUNT = 3;
// static constexpr uint8_t PIN_RX = 20;
// static constexpr uint8_t PIN_TX = 21;
// static constexpr uint32_t BAUD = 9600;
// static constexpr uint32_t PERIOD_MS = 1000;
// static constexpr uint32_t TIMEOUT_MS = 500;    // no first byte within this = timeout
// static constexpr uint32_t FRAME_GAP_US = 4000; // > 3.5 chars at 9600 (~3.6 ms): silence = end of reply

// HardwareSerial &mbSerial = Serial1;

// static uint16_t crc16(const uint8_t *buf, size_t len)
// {
//     uint16_t crc = 0xFFFF;
//     for (size_t i = 0; i < len; i++)
//     {
//         crc ^= buf[i];
//         for (uint8_t b = 0; b < 8; b++)
//             crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : crc >> 1;
//     }
//     return crc;
// }

// static void dumpHex(const char *tag, const uint8_t *buf, size_t len)
// {
//     Serial.print(tag);
//     for (size_t i = 0; i < len; i++)
//         Serial.printf(" %02X", buf[i]);
//     Serial.println();
// }

// // Reads one reply: waits up to TIMEOUT_MS for the first byte, then until the line is silent
// static size_t readReply(uint8_t *buf, size_t cap, uint32_t &firstByteMs)
// {
//     const uint32_t t0 = millis();
//     size_t len = 0;
//     uint32_t lastByteUs = 0;
//     while (true)
//     {
//         if (mbSerial.available())
//         {
//             const uint8_t b = mbSerial.read();
//             if (len == 0)
//                 firstByteMs = millis() - t0;
//             if (len < cap)
//                 buf[len] = b;
//             len++;
//             lastByteUs = micros();
//         }
//         else if (len == 0 && millis() - t0 >= TIMEOUT_MS)
//             return 0;
//         else if (len > 0 && micros() - lastByteUs > FRAME_GAP_US)
//             return len;
//         else
//             delay(0);
//     }
// }

// void setup()
// {
//     Serial.begin(115200);
//     pinMode(3, OUTPUT);
//     digitalWrite(3, HIGH);
//     mbSerial.begin(BAUD, SERIAL_8N1, PIN_RX, PIN_TX);
//     delay(500);
//     Serial.printf("\n[TEST] Modbus master, slaves");
//     for (uint8_t id : SLAVE_IDS)
//         Serial.printf(" %u", id);
//     Serial.printf(", FC03 regs %u..%u, %lu 8N1, RX %u TX %u\n",
//                   START_REG, START_REG + REG_COUNT - 1, (unsigned long)BAUD, PIN_RX, PIN_TX);
// }

// // One FC03 request / reply with the given slave, logged and decoded
// static void pollSlave(uint8_t slaveId, uint32_t n)
// {
//     uint8_t req[8] = {slaveId, 0x03, (uint8_t)(START_REG >> 8), (uint8_t)START_REG, 0x00, REG_COUNT};
//     const uint16_t crc = crc16(req, 6);
//     req[6] = crc & 0xFF; // CRC low byte first
//     req[7] = crc >> 8;

//     while (mbSerial.available()) // anything left from before = garbage / late reply, show it
//         Serial.printf("[junk] %02X\n", mbSerial.read());

//     Serial.printf("\n#%lu slave %u", (unsigned long)n, slaveId);
//     dumpHex(" TX:", req, sizeof(req));
//     mbSerial.write(req, sizeof(req));
//     mbSerial.flush(); // wait until the last bit is out

//     uint8_t rx[64];
//     uint32_t firstByteMs = 0;
//     const size_t len = readReply(rx, sizeof(rx), firstByteMs);
//     if (len == 0)
//     {
//         Serial.println("   RX: <timeout>");
//         return;
//     }
//     if (len > sizeof(rx))
//     {
//         Serial.printf("   RX: %u bytes, too long (garbage)\n", (unsigned)len);
//         return;
//     }
//     Serial.printf("   (+%lu ms)", (unsigned long)firstByteMs);
//     dumpHex(" RX:", rx, len);

//     // Decode
//     if (len < 5)
//         Serial.println("   too short");
//     else if (crc16(rx, len - 2) != (uint16_t)(rx[len - 2] | (rx[len - 1] << 8)))
//         Serial.println("   CRC BAD");
//     else if (rx[0] != slaveId)
//         Serial.printf("   from slave %u, expected %u\n", rx[0], slaveId);
//     else if (rx[1] == (0x03 | 0x80))
//         Serial.printf("   exception %u (1 illegal function, 2 illegal address, 3 illegal value)\n", rx[2]);
//     else if (rx[1] != 0x03 || rx[2] != REG_COUNT * 2 || len != (size_t)rx[2] + 5)
//         Serial.println("   unexpected reply format");
//     else
//     {
//         Serial.print("   CRC OK");
//         for (uint8_t i = 0; i < REG_COUNT; i++)
//             Serial.printf(" | reg %u = %u", START_REG + i, (rx[3 + 2 * i] << 8) | rx[4 + 2 * i]);
//         Serial.println();
//     }
// }

// void loop()
// {
//     static uint32_t n = 0;
//     n++;
//     for (uint8_t id : SLAVE_IDS)
//     {
//         pollSlave(id, n);
//         delay(INTER_SLAVE_MS);
//     }
//     delay(PERIOD_MS);

//     static uint32_t prev = millis();
//     if (millis() - prev > 60000)
//     {
//         prev = millis();
//         static bool state = true;
//         digitalWrite(3, state);
//         state = !state;
//     }
// }