#if !defined(TURBIDITY_H)
#define TURBIDITY_H

#include <Arduino.h>

/**
 * DFRobot SEN0189 style analog turbidity sensor. Same maths as the STM8 slave, in float.
 */
class Turbidity
{
public:
    static constexpr float ADC_VREF = 5.0f;    // V, Nano AVCC. Adjust for a divider / 3V3 supply
    static constexpr float ADC_STEPS = 1024.0f; // 10-bit ADC
    static constexpr float MAX_NTU = 3000.0f;   // DFRobot curve is only valid 0..3000 NTU

    // Near 0 V = disconnected / shorted, near VREF = saturated
    static bool isFault(float adc) { return adc < 16.0f || adc >= 1008.0f; }

    // Oversampled average, 0..1023
    static float readAdc(uint8_t pin, uint8_t samples)
    {
        uint32_t sum = 0;
        for (uint8_t i = 0; i < samples; i++)
            sum += analogRead(pin);
        return static_cast<float>(sum) / samples;
    }

    // NTU = -1120.4*V^2 + 5742.3*V - 4352.9, clamped to 0..3000. NAN on sensor fault.
    static float dfrobotNtu(float adc)
    {
        if (isFault(adc))
            return NAN;
        const float v = adc * ADC_VREF / ADC_STEPS;
        const float ntu = -1120.4f * v * v + 5742.3f * v - 4352.9f;
        return constrain(ntu, 0.0f, MAX_NTU);
    }

    // y = m*x + c, x = averaged ADC. NAN on sensor fault.
    static float calibratedNtu(float adc, float m, float c)
    {
        if (isFault(adc))
            return NAN;
        return m * adc + c;
    }
};

#endif // TURBIDITY_H
