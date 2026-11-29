#if !defined(SYS_INFO_H)
#define SYS_INFO_H

#include <Arduino.h>

/**
 * System log values. The ESP8266 has no min-free-heap counter, so the minimum is
 * tracked here: call sample() regularly (main loop) and after heavy work (TLS).
 */
class SysInfo
{
private:
    static uint32_t &minHeap()
    {
        static uint32_t value = UINT32_MAX;
        return value;
    }

public:
    static void sample()
    {
        const uint32_t heap = ESP.getFreeHeap();
        if (heap < minHeap())
            minHeap() = heap;
    }

    static uint32_t freeHeap() { return ESP.getFreeHeap(); }

    static uint32_t minFreeHeap()
    {
        sample();
        return minHeap();
    }

    static uint32_t largestBlock() { return ESP.getMaxFreeBlockSize(); }

    // rst_info.reason: 0 power on, 1 hardware WDT, 2 exception, 3 software WDT,
    // 4 software restart, 5 deep sleep wake, 6 external reset
    static uint16_t resetReason() { return static_cast<uint16_t>(ESP.getResetInfoPtr()->reason); }
};

#endif // SYS_INFO_H
