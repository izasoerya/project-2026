#if !defined(THERMISTOR_H)
#define THERMISTOR_H

#include <Arduino.h>
#include <math.h>

/**
 * 10k NTC (B = 3950) from the pin to GND, 10k series resistor from VCC to the pin.
 * The STM8 slave used a 33-point lookup table for the same divider; with float the
 * Beta equation is computed directly.
 */
class Thermistor
{
public:
    static constexpr float R_SERIES = 10000.0f; // ohm
    static constexpr float R_NOMINAL = 10000.0f; // ohm at T_NOMINAL
    static constexpr float T_NOMINAL = 25.0f;    // degC
    static constexpr float BETA = 3950.0f;
    static constexpr float KELVIN = 273.15f;

    // Same fault window as the STM8 slave: short to GND / open circuit
    static bool isFault(float adc) { return adc < 16.0f || adc >= 1008.0f; }

    // Temperature in degC, NAN on fault
    static float celsius(float adc)
    {
        if (isFault(adc))
            return NAN;
        const float r = R_SERIES * adc / (1023.0f - adc);
        const float invT = 1.0f / (T_NOMINAL + KELVIN) + log(r / R_NOMINAL) / BETA;
        return 1.0f / invT - KELVIN;
    }
};

#endif // THERMISTOR_H
