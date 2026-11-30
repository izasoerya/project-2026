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

// ---- Modbus RTU slave tester: holding registers 0..10, slave id 1, 9600 8N1 ----
// Supports FC03 (read holding), FC06 (write single), FC16 (write multiple).
// Register 10 is a live uptime counter (seconds) so you can see reads refresh;
// registers 0..9 start at 0,10,20..90 and keep whatever the master writes.
// #include <Arduino.h>

// static constexpr uint8_t SLAVE_ID = 1;
// static constexpr uint16_t REG_FIRST = 0;
// static constexpr uint16_t REG_COUNT = 11; // addresses 0..10
// static constexpr uint16_t REG_UPTIME = 10;
// static constexpr uint8_t PIN_RX = 0;
// static constexpr uint8_t PIN_TX = 1;
// static constexpr uint8_t PIN_DERE = 7; // RS485 DE+/RE tied: HIGH = transmit, LOW = receive
// static constexpr uint32_t BAUD = 9600;
// static constexpr uint32_t FRAME_GAP_US = 4000; // > 3.5 chars at 9600 (~3.6 ms): silence = new frame

// HardwareSerial &mbSerial = Serial1;
// static uint16_t holdingRegs[REG_COUNT];

// static void rs485Transmit() { digitalWrite(PIN_DERE, HIGH); }
// static void rs485Receive() { digitalWrite(PIN_DERE, LOW); }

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

// static void sendFrame(uint8_t *buf, size_t len) // buf must have 2 spare bytes for the CRC
// {
//     const uint16_t crc = crc16(buf, len);
//     buf[len++] = crc & 0xFF; // CRC low byte first
//     buf[len++] = crc >> 8;
//     rs485Transmit();
//     mbSerial.write(buf, len);
//     mbSerial.flush(); // wait until the last bit is out
//     rs485Receive();
//     dumpHex("   TX:", buf, len);
// }

// static void sendException(uint8_t fc, uint8_t code)
// {
//     uint8_t resp[5] = {SLAVE_ID, (uint8_t)(fc | 0x80), code};
//     Serial.printf("   exception %u\n", code);
//     sendFrame(resp, 3);
// }

// static bool rangeOk(uint16_t addr, uint16_t qty)
// {
//     return qty > 0 && addr >= REG_FIRST && (uint32_t)addr + qty <= (uint32_t)REG_FIRST + REG_COUNT;
// }

// // Returns the expected total frame length once enough bytes are in, 0 if unknown yet.
// static size_t expectedLen(const uint8_t *f, size_t len)
// {
//     if (len < 2)
//         return 0;
//     switch (f[1])
//     {
//     case 0x03:
//     case 0x06:
//         return 8;
//     case 0x10:
//         return len >= 7 ? 9 + f[6] : 0;
//     default:
//         return 8; // unknown function: assume 8 so we can answer "illegal function"
//     }
// }

// static void handleFrame(const uint8_t *f, size_t len)
// {
//     dumpHex("\nRX:", f, len);
//     if (crc16(f, len - 2) != (uint16_t)(f[len - 2] | (f[len - 1] << 8)))
//     {
//         Serial.println("   bad CRC, ignored");
//         return;
//     }
//     const uint8_t id = f[0];
//     if (id != SLAVE_ID && id != 0)
//     {
//         Serial.printf("   for slave %u, ignored\n", id);
//         return;
//     }
//     const bool broadcast = id == 0; // writes are applied, no reply
//     const uint8_t fc = f[1];
//     const uint16_t addr = (f[2] << 8) | f[3];
//     const uint16_t val = (f[4] << 8) | f[5]; // qty for 03/16, value for 06
//     uint8_t resp[5 + 2 * REG_COUNT + 2];

//     switch (fc)
//     {
//     case 0x03:
//         if (broadcast)
//             return;
//         if (val > 125 || !rangeOk(addr, val))
//             return sendException(fc, 0x02);
//         resp[0] = SLAVE_ID;
//         resp[1] = fc;
//         resp[2] = val * 2;
//         for (uint16_t i = 0; i < val; i++)
//         {
//             const uint16_t r = holdingRegs[addr - REG_FIRST + i];
//             resp[3 + 2 * i] = r >> 8;
//             resp[4 + 2 * i] = r & 0xFF;
//         }
//         Serial.printf("   read %u reg(s) from %u\n", val, addr);
//         return sendFrame(resp, 3 + 2 * val);

//     case 0x06:
//         if (!rangeOk(addr, 1))
//             return broadcast ? void() : sendException(fc, 0x02);
//         holdingRegs[addr - REG_FIRST] = val;
//         Serial.printf("   write reg %u = %u\n", addr, val);
//         if (broadcast)
//             return;
//         memcpy(resp, f, 6); // echo request
//         return sendFrame(resp, 6);

//     case 0x10:
//         if (val == 0 || val > 123 || f[6] != val * 2)
//             return broadcast ? void() : sendException(fc, 0x03);
//         if (!rangeOk(addr, val))
//             return broadcast ? void() : sendException(fc, 0x02);
//         for (uint16_t i = 0; i < val; i++)
//             holdingRegs[addr - REG_FIRST + i] = (f[7 + 2 * i] << 8) | f[8 + 2 * i];
//         Serial.printf("   write %u reg(s) from %u\n", val, addr);
//         if (broadcast)
//             return;
//         memcpy(resp, f, 6); // id, fc, addr, qty
//         return sendFrame(resp, 6);

//     default:
//         if (!broadcast)
//             sendException(fc, 0x01);
//     }
// }

// void setup()
// {
//     Serial.begin(115200);
//     pinMode(PIN_DERE, OUTPUT);
//     rs485Receive(); // listen by default
//     mbSerial.begin(BAUD, SERIAL_8N1, PIN_RX, PIN_TX);
//     for (uint16_t i = 0; i < REG_COUNT; i++)
//         holdingRegs[i] = i * 10;
//     delay(500);
//     Serial.printf("\n[TEST] Modbus slave id %u, holding regs %u..%u, %lu 8N1, RX %u TX %u DE/RE %u\n",
//                   SLAVE_ID, REG_FIRST, REG_FIRST + REG_COUNT - 1, (unsigned long)BAUD, PIN_RX, PIN_TX, PIN_DERE);
// }

// void loop()
// {
//     static uint8_t frame[64];
//     static size_t len = 0;
//     static uint32_t lastByteUs = 0;

//     holdingRegs[REG_UPTIME - REG_FIRST] = (uint16_t)(millis() / 1000);

//     while (mbSerial.available())
//     {
//         const uint8_t b = mbSerial.read();
//         const uint32_t now = micros();
//         if (len > 0 && now - lastByteUs > FRAME_GAP_US)
//         {
//             dumpHex("\n[drop partial]", frame, len);
//             len = 0;
//         }
//         lastByteUs = now;
//         if (len < sizeof(frame))
//             frame[len++] = b;
//         else
//             len = 0; // overflow: garbage, resync

//         const size_t need = expectedLen(frame, len);
//         if (need > sizeof(frame))
//             len = 0;
//         else if (need && len >= need)
//         {
//             handleFrame(frame, need);
//             len = 0;
//         }
//     }
// }
