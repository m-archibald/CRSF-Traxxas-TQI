#include "battery_adc.h"

void BatteryAdc::begin(int pin) {
    _pin = pin;
    analogReadResolution(12);
    analogSetPinAttenuation(_pin, ADC_11db);
    _seeded = false;
    _last_ms = 0;
}

uint8_t BatteryAdc::estimate2sPercent(uint16_t mv) {
    // 2S LiPo/Li-ion practical curve (6.40 V = 0%, 8.40 V = 100%)
    if (mv >= 8400) return 100;
    if (mv <= 6400) return 0;
    // Piecewise linear for better mid-range accuracy
    struct Pt { uint16_t mv; uint8_t pct; };
    static constexpr Pt CURVE[] = {
        { 6400,   0 },
        { 6800,  10 },
        { 7100,  25 },
        { 7400,  50 },
        { 7650,  70 },
        { 7950,  85 },
        { 8400, 100 },
    };
    for (size_t i = 1; i < sizeof(CURVE) / sizeof(CURVE[0]); ++i) {
        if (mv <= CURVE[i].mv) {
            const uint32_t span_mv = CURVE[i].mv - CURVE[i - 1].mv;
            const uint32_t span_p  = CURVE[i].pct - CURVE[i - 1].pct;
            return static_cast<uint8_t>(CURVE[i - 1].pct +
                                        ((mv - CURVE[i - 1].mv) * span_p) / span_mv);
        }
    }
    return 100;
}

void BatteryAdc::update(uint16_t warn_mv, uint16_t crit_mv, uint16_t scale_pm) {
    const uint32_t now = millis();
    if (_seeded && (now - _last_ms < SAMPLE_MS)) {
        return;
    }
    _last_ms = now;

    // Oversample 4x using ESP32-C3 eFuse-calibrated millivolt readout
    uint32_t sum_mv = 0;
    for (int i = 0; i < 4; ++i) {
        sum_mv += analogReadMilliVolts(_pin);
    }
    const uint16_t pin_mv = static_cast<uint16_t>(sum_mv / 4);
    const float raw_bat_mv = static_cast<float>(pin_mv) *
                             (static_cast<float>(R_HIGH_OHM + R_LOW_OHM) / static_cast<float>(R_LOW_OHM)) *
                             (static_cast<float>(scale_pm) / 1000.0f);

    if (!_seeded) {
        _ema_mv = raw_bat_mv;
        _seeded = true;
    } else {
        _ema_mv = _ema_mv * 0.85f + raw_bat_mv * 0.15f;
    }

    _st.adc_mv   = pin_mv;
    _st.mv       = static_cast<uint16_t>(_ema_mv + 0.5f);
    _st.usb_only = (_st.mv < USB_THRESH_MV);
    if (_st.usb_only) {
        _st.pct      = 0;
        _st.low_warn = false;
        _st.critical = false;
        return;
    }

    _st.pct = estimate2sPercent(_st.mv);

    if (_st.low_warn) {
        if (_st.mv >= warn_mv + HYSTERESIS_MV) _st.low_warn = false;
    } else if (_st.mv <= warn_mv) {
        _st.low_warn = true;
    }

    if (_st.critical) {
        if (_st.mv >= crit_mv + HYSTERESIS_MV) _st.critical = false;
    } else if (_st.mv <= crit_mv) {
        _st.critical = true;
        _st.low_warn = true;
    }
}
