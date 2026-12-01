#if !defined(WATCHDOG_H)
#define WATCHDOG_H

#include <Arduino.h>
#include <avr/wdt.h>
#include <avr/interrupt.h>

/**
 * Watchdog that works with the OLD Nano bootloader (ATmegaBOOT, board nanoatmega328).
 *
 * After a watchdog *reset* the AVR restarts with the watchdog still on at 16 ms (WDRF forces
 * WDE, WDP goes back to 0). The old bootloader never turns it off and waits ~1 s for an upload,
 * so it resets again and again: the board never reaches the program until a power cycle.
 *
 * So the watchdog runs in *interrupt* mode only (WDIE, never WDE): on timeout the ISR does a
 * software restart, a jump to the application reset vector (address 0). No hardware reset ever
 * happens, so the bootloader is skipped and its watchdog bug can't trigger. The C runtime
 * re-initialises RAM and the stack, Arduino init() / setup() re-configure the peripherals;
 * restartNow() first puts the interrupt sources back to their reset state.
 *
 * Limitation: a hang with interrupts disabled forever is not caught (the ISR can't run).
 */
class Watchdog
{
public:
    // 2 s timeout, interrupt mode
    static void begin()
    {
        cli();
        wdt_reset();
        MCUSR &= ~_BV(WDRF);
        WDTCSR = _BV(WDCE) | _BV(WDE);                     // timed change sequence
        WDTCSR = _BV(WDIE) | _BV(WDP2) | _BV(WDP1) | _BV(WDP0); // interrupt only, 2 s
        sei();
    }

    static void feed() { wdt_reset(); }

    // Software restart: same as a reset, without going through the bootloader
    static void restartNow()
    {
        cli();
        wdt_disable();

        // Interrupt sources back to their reset state, so nothing fires before setup() is ready
        UCSR0B = 0;                  // hardware UART (Serial)
        TIMSK0 = 0;                  // timer0 (millis)
        TIMSK1 = 0;                  // timer1 (AltSoftSerial)
        TIMSK2 = 0;                  // timer2
        TCCR1A = 0;
        TCCR1B = 0;
        ADCSRA = 0;                  // ADC
        PCICR = 0;                   // pin change (SoftwareSerial)
        PCMSK0 = PCMSK1 = PCMSK2 = 0;
        EIMSK = 0;                   // INT0 / INT1
        TIFR0 = TIFR1 = TIFR2 = 0xFF; // clear pending flags (write 1 to clear)
        PCIFR = 0xFF;
        EIFR = 0xFF;

        asm volatile("jmp 0");
        while (true)
            ;
    }
};

// Watchdog timeout: the main loop stopped feeding it
ISR(WDT_vect)
{
    Watchdog::restartNow();
}

#endif // WATCHDOG_H
