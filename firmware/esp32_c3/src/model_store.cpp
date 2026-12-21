#include "model_store.h"
#include <Preferences.h>
#include <string.h>
#include <stdlib.h>

namespace {
constexpr uint32_t CFG_MAGIC   = 0x54514935UL; // "TQI5" (No Pulses only for failsafe)
constexpr uint8_t  CFG_VERSION = 5;
constexpr const char *NVS_NS   = "tqi_cfg";
constexpr const char *NVS_KEY  = "radio";

inline int16_t clamp16(int32_t v, int16_t lo, int16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return static_cast<int16_t>(v);
}
} // namespace

void ModelStore::initEmptyModel(ModelConfig &m, uint8_t idx) {
    (void)idx;
    memset(&m, 0, sizeof(m));
    m.used          = 0;
    m.name[0]       = '\0';
    m.module_type   = MOD_NONE;
    m.rf_subproto   = 0;  // TQ2
    m.rf_rx_num     = idx;
    m.stm_telem_div   = 1;           // full rate when no RF active
    m.crsf_baud_idx   = 1;           // 400000 baud (EdgeTX default)
    m.crsf_rate_hz    = 250;         // 250 Hz default (up to 1000 Hz on 400k/921.6k)
    m.crsf_phase_lock = 1;           // EdgeTX 0x3A/0x10 OPENTX_SYNC enabled
    m.mix_count       = 0;
    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        m.subtrim[c] = 0;
        m.ch_min[c]  = 1000;
        m.ch_max[c]  = 2000;
        m.ch_rev[c]  = 0;
    }
}

void ModelStore::resetAllDefaults() {
    memset(&_cfg, 0, sizeof(_cfg));
    _cfg.magic   = CFG_MAGIC;
    _cfg.version = CFG_VERSION;
    _cfg.active_model = 0;
    _cfg.wifi_tx_power_quarter_dbm = 60; // 15.0 dBm

    // Hardware cal seeded from README.md measurements (all models start empty!)
    _cfg.cal[0] = {  40, 469, 1006, 8 }; // ST (PB0)
    _cfg.cal[1] = {  39, 549,  950, 8 }; // TH placeholder (uses thr_cal)
    _cfg.cal[2] = {  40, 512, 1023, 6 }; // TR (PB1)
    _cfg.cal[3] = {  40, 558, 1023, 6 }; // FN (PB3)
    _cfg.thr_cal = { 39, 950, 549, 751, 55, 8 };

    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        initEmptyModel(_cfg.models[i], i);
    }
    _thr_mode = THR_MODE_UNKNOWN;
}

void ModelStore::clearModel(uint8_t idx) {
    if (idx >= MAX_MODELS) return;
    initEmptyModel(_cfg.models[idx], idx);
}

bool ModelStore::createModel(uint8_t idx, const char *name) {
    if (idx >= MAX_MODELS) return false;
    initEmptyModel(_cfg.models[idx], idx);
    _cfg.models[idx].used = 1;
    if (name && name[0]) {
        strncpy(_cfg.models[idx].name, name, MODEL_NAME_LEN - 1);
    } else {
        snprintf(_cfg.models[idx].name, MODEL_NAME_LEN, "Model %u", idx + 1);
    }
    _cfg.models[idx].name[MODEL_NAME_LEN - 1] = '\0';
    return true;
}

bool ModelStore::duplicateModel(uint8_t src_idx, uint8_t dst_idx) {
    if (src_idx >= MAX_MODELS || dst_idx >= MAX_MODELS || src_idx == dst_idx) return false;
    if (!_cfg.models[src_idx].used) return false;
    _cfg.models[dst_idx] = _cfg.models[src_idx];
    _cfg.models[dst_idx].used = 1;
    _cfg.models[dst_idx].rf_rx_num = dst_idx; // unique Receiver Match ID by default
    size_t len = strlen(_cfg.models[dst_idx].name);
    if (len < MODEL_NAME_LEN - 2) {
        _cfg.models[dst_idx].name[len] = '*';
        _cfg.models[dst_idx].name[len + 1] = '\0';
    }
    return true;
}

bool ModelStore::setActiveModel(uint8_t idx) {
    if (idx >= MAX_MODELS) return false;
    _cfg.active_model = idx;
    return true;
}

void ModelStore::begin() {
    Preferences prefs;
    if (prefs.begin(NVS_NS, true)) {
        size_t len = prefs.getBytesLength(NVS_KEY);
        if (len == sizeof(RadioConfig)) {
            RadioConfig tmp;
            if (prefs.getBytes(NVS_KEY, &tmp, sizeof(tmp)) == sizeof(tmp) &&
                tmp.magic == CFG_MAGIC &&
                tmp.version == CFG_VERSION &&
                tmp.active_model < MAX_MODELS) {
                _cfg = tmp;
                prefs.end();
                return;
            }
        }
        prefs.end();
    }
    resetAllDefaults();
    save();
}

bool ModelStore::save() {
    _cfg.magic   = CFG_MAGIC;
    _cfg.version = CFG_VERSION;
    Preferences prefs;
    if (!prefs.begin(NVS_NS, false)) return false;
    size_t written = prefs.putBytes(NVS_KEY, &_cfg, sizeof(_cfg));
    prefs.end();
    return written == sizeof(_cfg);
}

bool ModelStore::activeModelUsesMpu() const {
    const ModelConfig &m = activeModel();
    if (!m.used) return false;
    uint8_t cnt = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
    for (uint8_t i = 0; i < cnt; ++i) {
        if (m.mixes[i].src >= SRC_MPU_X && m.mixes[i].src <= SRC_MPU_GZ) return true;
    }
    return false;
}

uint8_t ModelStore::maxChannelsFor(const ModelConfig &m) {
    if (!m.used) return 8;
    if (m.module_type == MOD_TRAXXAS_CYRF) {
        // Match Multi-Protocol TX Module maxes strictly
        return (m.rf_subproto == 1) ? 4 : 6; // TQ1=4ch, TQ2/TQi=6ch
    }
    if (m.module_type == MOD_ELRS_MLRS) {
        return 16; // CRSF 16x11-bit
    }
    return 8; // None / bench preview
}

uint8_t ModelStore::activeMaxChannels() const {
    return maxChannelsFor(activeModel());
}

void ModelStore::syncCalToStm8(TqiUart &uart) const {
    const auto &c = _cfg.cal;
    const auto &t = _cfg.thr_cal;
    uart.queueCal(c[0].min_raw, c[0].mid_raw, c[0].max_raw,
                  t.full_fwd, t.mid_50_50, t.mid_70_30, t.full_rev, t.window,
                  c[2].min_raw, c[2].mid_raw, c[2].max_raw,
                  c[3].min_raw, c[3].mid_raw, c[3].max_raw,
                  c[0].deadband, t.deadband, c[2].deadband, c[3].deadband);
}

void ModelStore::syncToStm8(TqiUart &uart) const {
    const ModelConfig &m = activeModel();
    uint8_t rf_mode = 0; // SCAN_ONLY
    uint8_t telem_div = m.stm_telem_div ? m.stm_telem_div : 1;
    const uint8_t max_ch = maxChannelsFor(m);

    if (m.used && m.module_type == MOD_TRAXXAS_CYRF) {
        if (m.rf_subproto == 1)      rf_mode = 2; // TQ1 (4ch)
        else if (m.rf_subproto == 2) rf_mode = 3; // TQi (6ch, experimental)
        else                         rf_mode = 1; // TQ2 (6ch)
        // Drop STM8->ESP32 UART telemetry dramatically so CYRF6936 RF timing stays priority
        if (telem_div < 80) telem_div = 80; // ~100 Hz default when CYRF active
    } else {
        telem_div = 1; // full ~8.3 kHz when no internal RF active
    }

    // ACK-paced strict order: CAL -> CLEAR_MIXES -> SET_MIX* -> SET_MODE (last!)
    uart.clearSyncQueue();
    syncCalToStm8(uart);
    uart.queueClearMixes();
    if (m.used && m.module_type == MOD_TRAXXAS_CYRF) {
        uint8_t cnt = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
        uint8_t sent = 0;
        for (uint8_t i = 0; i < cnt && sent < MAX_STM8_MIXES; ++i) {
            const MixLine &ml = m.mixes[i];
            if (ml.ch >= max_ch) continue;
            uart.queueMix(sent++, ml.ch, ml.src, ml.weight, ml.offset, ml.expo, ml.op, ml.gate);
        }
    }
    uart.queueMode(rf_mode, m.rf_rx_num, telem_div);
}

int16_t ModelStore::applyExpo(int16_t x, int8_t expo) {
    if (expo == 0) return x;
    int32_t xf = x;
    int32_t x3 = (xf * xf) / 1000;
    x3 = (x3 * xf) / 1000;
    int32_t e = expo;
    int32_t y = ((100 - e) * xf + e * x3) / 100;
    return clamp16(y, -1000, 1000);
}

int16_t ModelStore::mapLinear(uint16_t raw, const InputCal &c) {
    int32_t d = static_cast<int32_t>(raw) - static_cast<int32_t>(c.mid_raw);
    if (abs(d) <= c.deadband) return 0;
    if (d > 0) {
        int32_t span = static_cast<int32_t>(c.max_raw) - static_cast<int32_t>(c.mid_raw);
        if (span <= 0) return 0;
        return clamp16((d * 1000L) / span, 0, 1000);
    } else {
        int32_t span = static_cast<int32_t>(c.mid_raw) - static_cast<int32_t>(c.min_raw);
        if (span <= 0) return 0;
        return clamp16((d * 1000L) / span, -1000, 0);
    }
}

int16_t ModelStore::mapThrottle(uint16_t raw, bool fresh, bool &safe) {
    const ThrottleCal &t = _cfg.thr_cal;
    if (!fresh) {
        safe = false;
        return 0;
    }
    if (_thr_mode == THR_MODE_UNKNOWN) {
        if (abs(static_cast<int32_t>(raw) - static_cast<int32_t>(t.mid_50_50)) <= t.window) {
            _thr_mode = THR_MODE_50_50;
        } else if (abs(static_cast<int32_t>(raw) - static_cast<int32_t>(t.mid_70_30)) <= t.window) {
            _thr_mode = THR_MODE_70_30;
        } else {
            safe = false;
            return 0;
        }
    }
    safe = true;
    uint16_t mid = (_thr_mode == THR_MODE_70_30) ? t.mid_70_30 : t.mid_50_50;
    int32_t d = static_cast<int32_t>(mid) - static_cast<int32_t>(raw);
    if (abs(d) <= t.deadband) return 0;
    if (d > 0) {
        int32_t span = static_cast<int32_t>(mid) - static_cast<int32_t>(t.full_fwd);
        if (span <= 0) return 0;
        return clamp16((d * 1000L) / span, 0, 1000);
    } else {
        int32_t span = static_cast<int32_t>(t.full_rev) - static_cast<int32_t>(mid);
        if (span <= 0) return 0;
        return clamp16((d * 1000L) / span, -1000, 0);
    }
}

bool ModelStore::gateOpen(uint8_t gate, const TqiInput &in) const {
    switch (gate) {
        case GATE_ALWAYS: return true;
        case GATE_SW_ON:  return in.rocker;
        case GATE_SW_OFF: return !in.rocker;
        case GATE_MENU:   return in.menu;
        case GATE_SET:    return in.set;
        default:          return true;
    }
}

void ModelStore::evaluate(const TqiInput &in, bool fresh, MixerOutputs &out) {
    bool thr_safe = false;
    out.failsafe = !fresh;
    out.uses_mpu = activeModelUsesMpu();

    out.src_norm[SRC_NONE] = 0;
    out.src_norm[SRC_ST]   = fresh ? mapLinear(in.steering, _cfg.cal[0]) : 0;
    out.src_norm[SRC_TH]   = mapThrottle(in.throttle, fresh, thr_safe);
    out.src_norm[SRC_TR]   = fresh ? mapLinear(in.steering_trim, _cfg.cal[2]) : 0;
    out.src_norm[SRC_FN]   = fresh ? mapLinear(in.function_knob, _cfg.cal[3]) : 0;
    out.src_norm[SRC_SW]   = (fresh && in.rocker) ? 1000 : -1000;
    out.src_norm[SRC_MENU] = (fresh && in.menu)   ? 1000 : -1000;
    out.src_norm[SRC_SET]  = (fresh && in.set)    ? 1000 : -1000;
    out.src_norm[SRC_MAX]  = 1000;
    // MPU-6050 hooks (zero until IMU driver is added)
    for (uint8_t i = SRC_MPU_X; i <= SRC_MPU_GZ; ++i) {
        out.src_norm[i] = 0;
    }

    out.thr_mode = _thr_mode;
    out.thr_safe = thr_safe;

    int32_t acc[NUM_OUTPUT_CH] = {0};
    const ModelConfig &m = activeModel();
    out.max_ch      = maxChannelsFor(m);
    out.tx_suppress = !fresh; // No Pulses on link loss -> RX runs its own failsafe

    if (fresh && m.used) {
        uint8_t count = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
        for (uint8_t i = 0; i < count; ++i) {
            const MixLine &ml = m.mixes[i];
            if (ml.ch >= out.max_ch || ml.src >= SRC_COUNT) continue;
            if (!gateOpen(ml.gate, in)) continue;

            int16_t s = applyExpo(out.src_norm[ml.src], ml.expo);
            int32_t val = (static_cast<int32_t>(s) * ml.weight) / 100L + static_cast<int32_t>(ml.offset) * 10L;

            if (ml.op == OP_ADD) {
                acc[ml.ch] += val;
            } else if (ml.op == OP_REPLACE) {
                acc[ml.ch] = val;
            } else if (ml.op == OP_MULT) {
                acc[ml.ch] = (acc[ml.ch] * val) / 1000L;
            }
        }
    }

    for (uint8_t c = 0; c < NUM_OUTPUT_CH; ++c) {
        int32_t norm = 0;
        if (fresh) {
            norm = clamp16(acc[c], -1000, 1000);
            if (m.ch_rev[c]) norm = -norm;
        }
        out.ch_norm[c] = static_cast<int16_t>(norm);
        int32_t us = 1500 + (norm / 2) + (fresh ? m.subtrim[c] : 0);
        out.ch_us[c] = clamp16(us, m.ch_min[c], m.ch_max[c]);
    }
}
