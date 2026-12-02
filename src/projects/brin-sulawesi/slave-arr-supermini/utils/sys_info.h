#if !defined(SYS_INFO_H)
#define SYS_INFO_H

#include <Arduino.h>
#include <esp_system.h>

/**
 * System log values. The ESP32 tracks the min free heap itself; sample() is kept so the
 * call sites stay the same as slave-arr (ESP8266).
 */
class SysInfo
{
public:
    static void sample() {}

    static uint32_t freeHeap() { return ESP.getFreeHeap(); }

    static uint32_t minFreeHeap() { return ESP.getMinFreeHeap(); }

    static uint32_t largestBlock() { return ESP.getMaxAllocHeap(); }

    // esp_reset_reason_t: 1 power on, 2 external pin, 3 software restart, 4 panic,
    // 5 interrupt WDT, 6 task WDT, 7 other WDT, 8 deep sleep wake, 9 brownout
    static uint16_t resetReason() { return static_cast<uint16_t>(esp_reset_reason()); }
};

#endif // SYS_INFO_H
