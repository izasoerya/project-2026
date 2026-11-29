#if !defined(TIME_UTILS_H)
#define TIME_UTILS_H

#include <Arduino.h>

class TimeUtils
{
public:
    // Milliseconds since boot, 64-bit so it never wraps (millis() wraps after ~49 days)
    static uint64_t uptimeMs()
    {
        return micros64() / 1000ULL;
    }
};

#endif // TIME_UTILS_H
