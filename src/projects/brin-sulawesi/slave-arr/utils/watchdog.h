#if !defined(WATCHDOG_H)
#define WATCHDOG_H

#include <Arduino.h>
#include <Ticker.h>
extern "C"
{
#include <user_interface.h>
}

/**
 * Long software watchdog for the ESP8266, which only has the fixed ~3 s software WDT and
 * ~8 s hardware WDT. Those catch a loop that stops yielding; this one catches a loop that
 * still yields but never comes back (e.g. stuck waiting on the network).
 * A 1 s Ticker restarts the chip if feed() was not called for the timeout.
 */
class Watchdog
{
private:
    static volatile uint32_t &lastFeed()
    {
        static volatile uint32_t value = 0;
        return value;
    }

    static uint32_t &timeoutMs()
    {
        static uint32_t value = 0;
        return value;
    }

    static void check()
    {
        if (millis() - lastFeed() > timeoutMs())
            system_restart(); // SDK call, safe from the timer context (ESP.restart() is not)
    }

public:
    static void begin(uint32_t timeoutS)
    {
        static Ticker ticker;
        timeoutMs() = timeoutS * 1000UL;
        feed();
        ticker.attach(1.0f, check);
    }

    static void feed() { lastFeed() = millis(); }
};

#endif // WATCHDOG_H
