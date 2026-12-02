#if !defined(WATCHDOG_H)
#define WATCHDOG_H

#include <Arduino.h>
#include <esp_task_wdt.h>

/**
 * Long watchdog on the ESP32 task watchdog, same as master-arr: the loop task is
 * subscribed and the chip panics + restarts if feed() was not called for the timeout.
 * Catches a loop that still yields but never comes back (e.g. stuck waiting on the network).
 */
class Watchdog
{
public:
    static void begin(uint32_t timeoutS)
    {
        esp_task_wdt_init(timeoutS, true); // reconfigures the timeout if already initialised
        esp_task_wdt_add(NULL);            // current task (loopTask)
    }

    static void feed() { esp_task_wdt_reset(); }
};

#endif // WATCHDOG_H
