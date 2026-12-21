#pragma once

#include <Arduino.h>
#include <stdint.h>

/* ── 2S Battery Voltage Monitor on GPIO0 (ADC1_CH0) ─────────────────────── */
// Resistor divider: 20kΩ (high side, switched 2S+) / 6.8kΩ (low side, GND)
// Ratio = (20 + 6.8) / 6.8 = 3.94118x (8.40 V -> 2.131 V at GPIO0)

struct BatteryStatus {
    uint16_t mv        = 0;     // smoothed battery voltage (mV)
    uint16_t adc_mv    = 0;     // raw factory-calibrated pin voltage (mV)
    uint8_t  pct       = 0;     // 0..100% 2S LiPo/Li-ion estimate
    bool     usb_only  = true;  // < 1.0 V (no battery connected)
    bool     low_warn  = false; // <= vbat_warn_mv (with 150 mV hysteresis)
    bool     critical  = false; // <= vbat_crit_mv (with 150 mV hysteresis)
};

class BatteryAdc {
public:
    static constexpr int      PIN_VBAT       = 0;      // GPIO0 / ADC1_CH0
    static constexpr uint32_t R_HIGH_OHM     = 20000;
    static constexpr uint32_t R_LOW_OHM      = 6800;
    static constexpr uint32_t SAMPLE_MS      = 50;     // 20 Hz EMA update
    static constexpr uint16_t HYSTERESIS_MV  = 150;
    static constexpr uint16_t USB_THRESH_MV  = 1000;

    void begin(int pin = PIN_VBAT);
    void update(uint16_t warn_mv, uint16_t crit_mv, uint16_t scale_pm = 1000);

    const BatteryStatus &status() const { return _st; }
    static uint8_t estimate2sPercent(uint16_t mv);

private:
    int           _pin         = PIN_VBAT;
    uint32_t      _last_ms     = 0;
    float         _ema_mv      = 0.0f;
    bool          _seeded      = false;
    BatteryStatus _st{};
};
