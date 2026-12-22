#include "model_store.h"
#include <LittleFS.h>
#include <string.h>
#include <stdlib.h>

namespace {
constexpr uint32_t    CFG_MAGIC    = 0x54514935UL; // "TQI5"
constexpr uint8_t     CFG_VERSION  = 5;
constexpr const char *RADIO_PATH   = "/radio.json";
constexpr const char *MODELS_DIR   = "/models";

inline int16_t clamp16(int32_t v, int16_t lo, int16_t hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return static_cast<int16_t>(v);
}

void appendJsonStr(String &s, const char *src) {
    s += '"';
    for (const char *p = src; *p; ++p) {
        if (*p == '"' || *p == '\\') { s += '\\'; s += *p; }
        else if (*p >= 0x20 && *p <= 0x7E) s += *p;
    }
    s += '"';
}

// Find `"key":` inside s[start..end), returning index of first non-space char after ':'
int findKeyIn(const String &s, const char *key, int start, int end) {
    char pat[36];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const size_t pat_len = strlen(pat);
    int pos = start;
    while (pos < end) {
        int idx = s.indexOf(pat, pos);
        if (idx < 0 || idx >= end) return -1;
        int p = idx + static_cast<int>(pat_len);
        while (p < end && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++;
        if (p < end && s[p] == ':') {
            p++;
            while (p < end && (s[p] == ' ' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++;
            return p;
        }
        pos = idx + static_cast<int>(pat_len);
    }
    return -1;
}

bool getIntIn(const String &s, const char *key, int start, int end, int32_t &out) {
    int p = findKeyIn(s, key, start, end);
    if (p < 0) return false;
    char *endp = nullptr;
    long v = strtol(s.c_str() + p, &endp, 10);
    if (endp == s.c_str() + p) return false;
    out = static_cast<int32_t>(v);
    return true;
}

bool getStrIn(const String &s, const char *key, int start, int end, char *out, size_t max_len) {
    int p = findKeyIn(s, key, start, end);
    if (p < 0 || p >= end || s[p] != '"') return false;
    p++;
    size_t n = 0;
    while (p < end && s[p] != '"' && n < max_len - 1) {
        char c = s[p++];
        if (c == '\\' && p < end) c = s[p++];
        if (c >= 0x20 && c <= 0x7E) out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

template <typename T>
void getIntArrayIn(const String &s, const char *key, int start, int end, T *arr, size_t max_n) {
    int p = findKeyIn(s, key, start, end);
    if (p < 0 || p >= end || s[p] != '[') return;
    p++;
    size_t i = 0;
    while (p < end && s[p] != ']' && i < max_n) {
        while (p < end && (s[p] == ' ' || s[p] == ',' || s[p] == '\t' || s[p] == '\n' || s[p] == '\r')) p++;
        if (p >= end || s[p] == ']') break;
        char *endp = nullptr;
        long v = strtol(s.c_str() + p, &endp, 10);
        if (endp == s.c_str() + p) break;
        arr[i++] = static_cast<T>(v);
        p = static_cast<int>(endp - s.c_str());
    }
}

void modelPath(uint8_t idx, char *out, size_t max_len) {
    snprintf(out, max_len, "%s/%u.json", MODELS_DIR, idx);
}

bool readFileToString(const char *path, String &out) {
    if (!LittleFS.exists(path)) return false;
    File f = LittleFS.open(path, "r");
    if (!f) return false;
    out = f.readString();
    f.close();
    return out.length() > 0;
}

void parseMixes(const String &s, int start, int end, ModelConfig &m) {
    m.mix_count = 0;
    int p = findKeyIn(s, "mixes", start, end);
    if (p < 0 || p >= end || s[p] != '[') return;
    p++;
    while (p < end && m.mix_count < MAX_MIXES) {
        int obj_s = s.indexOf('{', p);
        int arr_e = s.indexOf(']', p);
        if (obj_s < 0 || obj_s >= end || (arr_e >= 0 && arr_e < obj_s)) break;
        int obj_e = s.indexOf('}', obj_s + 1);
        if (obj_e < 0 || obj_e > end) break;

        MixLine &ml = m.mixes[m.mix_count];
        memset(&ml, 0, sizeof(ml));
        int32_t v = 0;
        if (getIntIn(s, "ch", obj_s, obj_e, v))     ml.ch     = static_cast<uint8_t>(clamp16(v, 0, NUM_OUTPUT_CH - 1));
        if (getIntIn(s, "src", obj_s, obj_e, v))    ml.src    = static_cast<uint8_t>(clamp16(v, 0, SRC_COUNT - 1));
        if (getIntIn(s, "weight", obj_s, obj_e, v)) ml.weight = static_cast<int8_t>(clamp16(v, -100, 100));
        if (getIntIn(s, "offset", obj_s, obj_e, v)) ml.offset = static_cast<int8_t>(clamp16(v, -100, 100));
        if (getIntIn(s, "expo", obj_s, obj_e, v))   ml.expo   = static_cast<int8_t>(clamp16(v, -100, 100));
        if (getIntIn(s, "op", obj_s, obj_e, v))     ml.op     = static_cast<uint8_t>(clamp16(v, 0, OP_REPLACE));
        if (getIntIn(s, "gate", obj_s, obj_e, v))   ml.gate   = static_cast<uint8_t>(clamp16(v, 0, GATE_TRG_ENG));
        getStrIn(s, "name", obj_s, obj_e, ml.name, sizeof(ml.name));
        m.mix_count++;
        p = obj_e + 1;
    }
}
} // namespace

void ModelStore::initEmptyModel(ModelConfig &m, uint8_t idx) {
    memset(&m, 0, sizeof(m));
    m.used            = 0;
    m.name[0]         = '\0';
    m.module_type     = MOD_NONE;
    m.rf_subproto     = 0;           // TQ2
    m.rf_rx_num       = idx;
    m.stm_telem_div   = 1;           // full rate when no RF active
    m.crsf_baud_idx   = 1;           // 400000 baud (EdgeTX default)
    m.crsf_rate_hz    = 250;         // 250 Hz default (up to 1000 Hz on 400k/921.6k)
    m.crsf_phase_lock = 1;           // EdgeTX 0x3A/0x10 OPENTX_SYNC enabled
    m.mc3_rev_db      = 8;           // 8% reverse deadband / turn-gate threshold
    m.mc3_turn_db     = 5;           // 5% light pull opens TRG turn/look-around gate
    m.mc3_fwd_db      = 25;          // 25% pull before forward speed ramps 0->100%
    m.arm_guard       = 0;           // enabled by default on ELRS Quad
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
    _cfg.wifi_ssid[0] = '\0';
    _cfg.wifi_pass[0] = '\0';
    strncpy(_cfg.wifi_host, "tqi", WIFI_HOST_LEN - 1);
    _cfg.wifi_host[WIFI_HOST_LEN - 1] = '\0';
    _cfg.vbat_warn_mv  = 6800; // 3.40 V/cell (2S)
    _cfg.vbat_crit_mv  = 6400; // 3.20 V/cell (2S)
    _cfg.vbat_scale_pm = 1000; // 1.000x exact 20k/6.8k ratio
    _cfg.oled_height   = 32;   // half-height 128x32 default
    _cfg.oled_flip     = 1;    // mounted upside down (180 deg)
    // Live-verified: right-side-down gave +Z, upright gave -X -> (+fwd,+right,+up) = (+Y,-Z,-X)
    _cfg.mpu           = {};
    _cfg.mpu.axis_fwd   =  2;
    _cfg.mpu.axis_right = -3;
    _cfg.mpu.axis_up    = -1;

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
    _arm_guard_locked = true;
}

size_t ModelStore::fsUsedBytes() const {
    return _fs_ok ? LittleFS.usedBytes() : 0;
}

size_t ModelStore::fsTotalBytes() const {
    return _fs_ok ? LittleFS.totalBytes() : 0;
}

bool ModelStore::writeAtomic(const char *path, const String &content) {
    char tmp[48];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    File f = LittleFS.open(tmp, "w");
    if (!f) return false;
    size_t written = f.print(content);
    f.flush();
    f.close();
    if (written != content.length()) {
        LittleFS.remove(tmp);
        return false;
    }
    if (LittleFS.exists(path)) {
        LittleFS.remove(path);
    }
    return LittleFS.rename(tmp, path);
}

bool ModelStore::loadRadio() {
    String s;
    if (!readFileToString(RADIO_PATH, s)) return false;
    const int end = static_cast<int>(s.length());
    int32_t v = 0;

    if (getIntIn(s, "active", 0, end, v) && v >= 0 && v < MAX_MODELS) {
        _cfg.active_model = static_cast<uint8_t>(v);
    }
    if (getIntIn(s, "wifi_pwr", 0, end, v) && v >= 8 && v <= 78) {
        _cfg.wifi_tx_power_quarter_dbm = static_cast<uint8_t>(v);
    }
    getStrIn(s, "wifi_ssid", 0, end, _cfg.wifi_ssid, sizeof(_cfg.wifi_ssid));
    getStrIn(s, "wifi_pass", 0, end, _cfg.wifi_pass, sizeof(_cfg.wifi_pass));
    if (getStrIn(s, "wifi_host", 0, end, _cfg.wifi_host, sizeof(_cfg.wifi_host)) &&
        _cfg.wifi_host[0] == '\0') {
        strncpy(_cfg.wifi_host, "tqi", WIFI_HOST_LEN - 1);
        _cfg.wifi_host[WIFI_HOST_LEN - 1] = '\0';
    }
    if (getIntIn(s, "vbat_warn", 0, end, v) && v >= 5600 && v <= 8200) {
        _cfg.vbat_warn_mv = static_cast<uint16_t>(v);
    }
    if (getIntIn(s, "vbat_crit", 0, end, v) && v >= 5200 && v <= 7800) {
        _cfg.vbat_crit_mv = static_cast<uint16_t>(v);
    }
    if (getIntIn(s, "vbat_scale", 0, end, v) && v >= 850 && v <= 1150) {
        _cfg.vbat_scale_pm = static_cast<uint16_t>(v);
    }
    if (getIntIn(s, "oled_h", 0, end, v) && (v == 32 || v == 64)) {
        _cfg.oled_height = static_cast<uint8_t>(v);
    }
    if (getIntIn(s, "oled_flip", 0, end, v)) {
        _cfg.oled_flip = v ? 1 : 0;
    }
    int32_t ax[3] = { _cfg.mpu.axis_fwd, _cfg.mpu.axis_right, _cfg.mpu.axis_up };
    getIntArrayIn(s, "imu_axes", 0, end, ax, 3);
    if (ax[0] >= -3 && ax[0] <= 3 && ax[0] != 0) _cfg.mpu.axis_fwd   = static_cast<int8_t>(ax[0]);
    if (ax[1] >= -3 && ax[1] <= 3 && ax[1] != 0) _cfg.mpu.axis_right = static_cast<int8_t>(ax[1]);
    if (ax[2] >= -3 && ax[2] <= 3 && ax[2] != 0) _cfg.mpu.axis_up    = static_cast<int8_t>(ax[2]);
    int32_t gb[3] = { 0, 0, 0 };
    if (findKeyIn(s, "imu_gbias", 0, end) >= 0) {
        getIntArrayIn(s, "imu_gbias", 0, end, gb, 3);
        _cfg.mpu.gyro_bias[0] = gb[0] * 0.01f;
        _cfg.mpu.gyro_bias[1] = gb[1] * 0.01f;
        _cfg.mpu.gyro_bias[2] = gb[2] * 0.01f;
    }
    if (getIntIn(s, "imu_nroll", 0, end, v))     _cfg.mpu.neutral_roll_deg  = v * 0.1f;
    if (getIntIn(s, "imu_npitch", 0, end, v))    _cfg.mpu.neutral_pitch_deg = v * 0.1f;
    if (getIntIn(s, "imu_tilt_full", 0, end, v) && v >= 10 && v <= 90)  _cfg.mpu.tilt_full_deg     = static_cast<float>(v);
    if (getIntIn(s, "imu_tilt_db", 0, end, v) && v >= 0 && v <= 150)    _cfg.mpu.tilt_deadband_deg = v * 0.1f;
    if (getIntIn(s, "imu_yaw_full", 0, end, v) && v >= 20 && v <= 400)  _cfg.mpu.yaw_full_dps      = static_cast<float>(v);
    if (getIntIn(s, "imu_yaw_db", 0, end, v) && v >= 0 && v <= 50)      _cfg.mpu.yaw_deadband_dps  = static_cast<float>(v);
    for (uint8_t i = 0; i < NUM_ANALOG_IN; ++i) {
        char key[8];
        snprintf(key, sizeof(key), "cal%u", i);
        uint16_t a[4] = { _cfg.cal[i].min_raw, _cfg.cal[i].mid_raw, _cfg.cal[i].max_raw, _cfg.cal[i].deadband };
        getIntArrayIn(s, key, 0, end, a, 4);
        _cfg.cal[i] = { a[0], a[1], a[2], static_cast<uint8_t>(a[3] > 64 ? 64 : a[3]) };
    }
    uint16_t t[6] = {
        _cfg.thr_cal.full_fwd, _cfg.thr_cal.full_rev, _cfg.thr_cal.mid_50_50,
        _cfg.thr_cal.mid_70_30, _cfg.thr_cal.window, _cfg.thr_cal.deadband
    };
    getIntArrayIn(s, "thr", 0, end, t, 6);
    _cfg.thr_cal = { t[0], t[1], t[2], t[3], t[4], static_cast<uint8_t>(t[5] > 64 ? 64 : t[5]) };
    return true;
}

bool ModelStore::loadModel(uint8_t idx) {
    if (idx >= MAX_MODELS) return false;
    char path[32];
    modelPath(idx, path, sizeof(path));
    String s;
    if (!readFileToString(path, s)) return false;

    ModelConfig &m = _cfg.models[idx];
    initEmptyModel(m, idx); // defaults cover any newly-added fields in future firmware

    const int end = static_cast<int>(s.length());
    int32_t v = 0;
    if (getIntIn(s, "used", 0, end, v))      m.used = v ? 1 : 0;
    getStrIn(s, "name", 0, end, m.name, sizeof(m.name));
    if (getIntIn(s, "mod", 0, end, v))       m.module_type = static_cast<uint8_t>(clamp16(v, 0, MOD_ELRS_MLRS));
    if (getIntIn(s, "subproto", 0, end, v))  m.rf_subproto = static_cast<uint8_t>(clamp16(v, 0, 2));
    if (getIntIn(s, "rxnum", 0, end, v))     m.rf_rx_num = static_cast<uint8_t>(clamp16(v, 0, 15));
    if (getIntIn(s, "tdiv", 0, end, v))      m.stm_telem_div = static_cast<uint8_t>(clamp16(v, 1, 250));
    if (getIntIn(s, "crsf_baud", 0, end, v)) m.crsf_baud_idx = static_cast<uint8_t>(clamp16(v, 0, 2));
    if (getIntIn(s, "crsf_rate", 0, end, v)) m.crsf_rate_hz = static_cast<uint16_t>(clamp16(v, 50, 1000));
    if (getIntIn(s, "crsf_lock", 0, end, v)) m.crsf_phase_lock = v ? 1 : 0;
    if (getIntIn(s, "mc3_rev", 0, end, v))   m.mc3_rev_db  = static_cast<uint8_t>(clamp16(v, 0, 40));
    if (getIntIn(s, "mc3_turn", 0, end, v))  m.mc3_turn_db = static_cast<uint8_t>(clamp16(v, 0, 40));
    if (getIntIn(s, "mc3_fwd", 0, end, v))   m.mc3_fwd_db  = static_cast<uint8_t>(clamp16(v, 5, 70));
    if (m.mc3_fwd_db < m.mc3_turn_db)        m.mc3_fwd_db  = m.mc3_turn_db;
    if (getIntIn(s, "arm_guard", 0, end, v)) m.arm_guard   = v ? 1 : 0;

    getIntArrayIn(s, "sub", 0, end, m.subtrim, NUM_OUTPUT_CH);
    getIntArrayIn(s, "min", 0, end, m.ch_min, NUM_OUTPUT_CH);
    getIntArrayIn(s, "max", 0, end, m.ch_max, NUM_OUTPUT_CH);
    getIntArrayIn(s, "rev", 0, end, m.ch_rev, NUM_OUTPUT_CH);
    parseMixes(s, 0, end, m);
    return true;
}

bool ModelStore::saveRadio() {
    if (!_fs_ok) return false;
    String s;
    s.reserve(512);
    s += "{\"v\":1,\"active\":"; s += _cfg.active_model;
    s += ",\"wifi_pwr\":"; s += _cfg.wifi_tx_power_quarter_dbm;
    s += ",\"wifi_ssid\":"; appendJsonStr(s, _cfg.wifi_ssid);
    s += ",\"wifi_pass\":"; appendJsonStr(s, _cfg.wifi_pass);
    s += ",\"wifi_host\":"; appendJsonStr(s, _cfg.wifi_host);
    s += ",\"vbat_warn\":"; s += _cfg.vbat_warn_mv;
    s += ",\"vbat_crit\":"; s += _cfg.vbat_crit_mv;
    s += ",\"vbat_scale\":"; s += _cfg.vbat_scale_pm;
    s += ",\"oled_h\":"; s += _cfg.oled_height;
    s += ",\"oled_flip\":"; s += _cfg.oled_flip;
    s += ",\"imu_axes\":["; s += _cfg.mpu.axis_fwd; s += ','; s += _cfg.mpu.axis_right; s += ','; s += _cfg.mpu.axis_up; s += ']';
    s += ",\"imu_gbias\":[";
    s += static_cast<int32_t>(_cfg.mpu.gyro_bias[0] * 100.0f); s += ',';
    s += static_cast<int32_t>(_cfg.mpu.gyro_bias[1] * 100.0f); s += ',';
    s += static_cast<int32_t>(_cfg.mpu.gyro_bias[2] * 100.0f); s += ']';
    s += ",\"imu_nroll\":"; s += static_cast<int32_t>(_cfg.mpu.neutral_roll_deg * 10.0f);
    s += ",\"imu_npitch\":"; s += static_cast<int32_t>(_cfg.mpu.neutral_pitch_deg * 10.0f);
    s += ",\"imu_tilt_full\":"; s += static_cast<int32_t>(_cfg.mpu.tilt_full_deg + 0.5f);
    s += ",\"imu_tilt_db\":"; s += static_cast<int32_t>(_cfg.mpu.tilt_deadband_deg * 10.0f + 0.5f);
    s += ",\"imu_yaw_full\":"; s += static_cast<int32_t>(_cfg.mpu.yaw_full_dps + 0.5f);
    s += ",\"imu_yaw_db\":"; s += static_cast<int32_t>(_cfg.mpu.yaw_deadband_dps + 0.5f);
    for (uint8_t i = 0; i < NUM_ANALOG_IN; ++i) {
        s += ",\"cal"; s += i; s += "\":[";
        s += _cfg.cal[i].min_raw; s += ',';
        s += _cfg.cal[i].mid_raw; s += ',';
        s += _cfg.cal[i].max_raw; s += ',';
        s += _cfg.cal[i].deadband; s += ']';
    }
    s += ",\"thr\":[";
    s += _cfg.thr_cal.full_fwd; s += ',';
    s += _cfg.thr_cal.full_rev; s += ',';
    s += _cfg.thr_cal.mid_50_50; s += ',';
    s += _cfg.thr_cal.mid_70_30; s += ',';
    s += _cfg.thr_cal.window; s += ',';
    s += _cfg.thr_cal.deadband; s += "]}";
    return writeAtomic(RADIO_PATH, s);
}

bool ModelStore::saveModel(uint8_t idx) {
    if (!_fs_ok || idx >= MAX_MODELS) return false;
    if (!LittleFS.exists(MODELS_DIR)) {
        LittleFS.mkdir(MODELS_DIR);
    }
    char path[32];
    modelPath(idx, path, sizeof(path));
    const ModelConfig &m = _cfg.models[idx];
    if (!m.used) {
        if (LittleFS.exists(path)) return LittleFS.remove(path);
        return true;
    }

    String s;
    s.reserve(1024);
    s += "{\"v\":1,\"used\":1,\"name\":"; appendJsonStr(s, m.name);
    s += ",\"mod\":"; s += m.module_type;
    s += ",\"subproto\":"; s += m.rf_subproto;
    s += ",\"rxnum\":"; s += m.rf_rx_num;
    s += ",\"tdiv\":"; s += m.stm_telem_div;
    s += ",\"crsf_baud\":"; s += m.crsf_baud_idx;
    s += ",\"crsf_rate\":"; s += m.crsf_rate_hz;
    s += ",\"crsf_lock\":"; s += m.crsf_phase_lock;
    s += ",\"mc3_rev\":"; s += m.mc3_rev_db;
    s += ",\"mc3_turn\":"; s += m.mc3_turn_db;
    s += ",\"mc3_fwd\":"; s += m.mc3_fwd_db;
    s += ",\"arm_guard\":"; s += m.arm_guard;
    s += ",\"sub\":[";
    for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.subtrim[k]; }
    s += "],\"min\":[";
    for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_min[k]; }
    s += "],\"max\":[";
    for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_max[k]; }
    s += "],\"rev\":[";
    for (uint8_t k = 0; k < NUM_OUTPUT_CH; ++k) { if (k) s += ','; s += m.ch_rev[k]; }
    s += "],\"mixes\":[";
    uint8_t cnt = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
    for (uint8_t k = 0; k < cnt; ++k) {
        if (k) s += ',';
        const MixLine &ml = m.mixes[k];
        s += "{\"ch\":"; s += ml.ch;
        s += ",\"src\":"; s += ml.src;
        s += ",\"weight\":"; s += ml.weight;
        s += ",\"offset\":"; s += ml.offset;
        s += ",\"expo\":"; s += ml.expo;
        s += ",\"op\":"; s += ml.op;
        s += ",\"gate\":"; s += ml.gate;
        s += ",\"name\":"; appendJsonStr(s, ml.name);
        s += '}';
    }
    s += "]}";
    return writeAtomic(path, s);
}

bool ModelStore::save() {
    bool ok = saveRadio();
    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        ok = saveModel(i) && ok;
    }
    return ok;
}

static void setMixLine(ModelConfig &m, uint8_t ch, uint8_t src, int8_t weight,
                       int8_t offset, int8_t expo, uint8_t op, uint8_t gate, const char *name) {
    if (m.mix_count >= MAX_MIXES) return;
    MixLine &ml = m.mixes[m.mix_count++];
    memset(&ml, 0, sizeof(ml));
    ml.ch     = ch;
    ml.src    = src;
    ml.weight = weight;
    ml.offset = offset;
    ml.expo   = expo;
    ml.op     = op;
    ml.gate   = gate;
    strncpy(ml.name, name, MIX_NAME_LEN - 1);
    ml.name[MIX_NAME_LEN - 1] = '\0';
}

void ModelStore::seedDefaultModels() {
    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        initEmptyModel(_cfg.models[i], i);
    }

    // Slot 1: Traxxas TQ2 (internal CYRF6936, 6 ch, RF-priority telemetry)
    {
        ModelConfig &m = _cfg.models[0];
        m.used          = 1;
        strncpy(m.name, "Traxxas TQ2", MODEL_NAME_LEN - 1);
        m.module_type   = MOD_TRAXXAS_CYRF;
        m.rf_subproto   = 0;  // TQ2 (6 ch)
        m.rf_rx_num     = 0;
        m.stm_telem_div = 80; // RF priority
        setMixLine(m, 0, SRC_ST, 100, 0, 20, OP_ADD, GATE_ALWAYS, "Steer");
        setMixLine(m, 0, SRC_TR,  20, 0,  0, OP_ADD, GATE_ALWAYS, "StTrim");
        setMixLine(m, 1, SRC_TH, 100, 0, 15, OP_ADD, GATE_ALWAYS, "Throttle");
        setMixLine(m, 2, SRC_SW, 100, 0,  0, OP_ADD, GATE_ALWAYS, "Rocker");
        setMixLine(m, 3, SRC_FN, 100, 0,  0, OP_ADD, GATE_ALWAYS, "FnKnob");
    }

    // Slot 2: ELRS RC Car (external CRSF, 921.6k / 500 Hz, 16 ch)
    {
        ModelConfig &m = _cfg.models[1];
        m.used            = 1;
        strncpy(m.name, "ELRS RC Car", MODEL_NAME_LEN - 1);
        m.module_type     = MOD_ELRS_MLRS;
        m.crsf_baud_idx   = 2;   // 921600 baud
        m.crsf_rate_hz    = 500; // 500 Hz
        m.crsf_phase_lock = 1;
        setMixLine(m, 0, SRC_ST, 100, 0, 20, OP_ADD, GATE_ALWAYS, "Steer");
        setMixLine(m, 0, SRC_TR,  20, 0,  0, OP_ADD, GATE_ALWAYS, "StTrim");
        setMixLine(m, 1, SRC_TH, 100, 0, 15, OP_ADD, GATE_ALWAYS, "Throttle");
        setMixLine(m, 2, SRC_SW, 100, 0,  0, OP_ADD, GATE_ALWAYS, "Rocker");
        setMixLine(m, 3, SRC_FN, 100, 0,  0, OP_ADD, GATE_ALWAYS, "FnKnob");
        setMixLine(m, 4, SRC_MPU_X, 50, 0, 10, OP_ADD, GATE_ALWAYS, "ImuRoll");
    }

    // Slot 3: ELRS Quad (DJI Motion Controller 3 style, AETR, 70/30 trigger, no strafe)
    //   Trigger zones (TH 70/30):
    //     [ -100% ..  -8% ] : reverse/brake ramped smoothly 0 -> -100% (full strength!)
    //     [   -8% ..  +5% ] : neutral / turning locked (no accidental drift or spin)
    //     [   +5% .. +25% ] : light pull = look/turn ONLY (hovering in place, MC3_FWD=0)
    //     [  +25% .. +100%] : pull past 25% = fly forward ramped smoothly 0 -> +100%
    //   CH1 Roll (A)     : IMU_ROLL (+35%, TRG_ENG) — subtle coordinated bank into turns
    //   CH2 Pitch (E)    : MC3_FWD (+100%, 20% expo) — forward/hover/reverse from 70/30 trigger
    //   CH3 Throttle (T) : ST wheel (+100%, 25% expo) — altitude climb/descend (hover @ center)
    //   CH4 Yaw (R)      : IMU_YAW_R (+100%) + IMU_ROLL (+60%), gated by TRG_ENG
    //   CH5 Arm          : ROCKER switch
    //   CH6 Flight Mode  : FN knob
    //   CH7 Gimbal Pitch : IMU_PITCH (+100%, 20% expo)
    {
        ModelConfig &m = _cfg.models[2];
        m.used            = 1;
        strncpy(m.name, "ELRS Quad", MODEL_NAME_LEN - 1);
        m.module_type     = MOD_ELRS_MLRS;
        m.crsf_baud_idx   = 2;   // 921600 baud
        m.crsf_rate_hz    = 500; // 500 Hz
        m.crsf_phase_lock = 1;
        m.arm_guard       = 1;   // block arming if ROCKER is ON at boot/switch
        setMixLine(m, 0, SRC_MPU_X,  35, 0, 25, OP_ADD, GATE_TRG_ENG, "CoordBank");
        setMixLine(m, 1, SRC_MC3_FWD,100, 0, 20, OP_ADD, GATE_ALWAYS,  "MC3Speed");
        setMixLine(m, 2, SRC_ST,    100, 0, 25, OP_ADD, GATE_ALWAYS,  "Altitude");
        setMixLine(m, 3, SRC_MPU_Z, 100, 0, 30, OP_ADD, GATE_TRG_ENG, "YawPan");
        setMixLine(m, 3, SRC_MPU_X,  60, 0, 25, OP_ADD, GATE_TRG_ENG, "TiltTurn");
        setMixLine(m, 4, SRC_SW,    100, 0,  0, OP_ADD, GATE_ALWAYS,  "Arm");
        setMixLine(m, 5, SRC_FN,    100, 0,  0, OP_ADD, GATE_ALWAYS,  "FltMode");
        setMixLine(m, 6, SRC_MPU_Y, 100, 0, 20, OP_ADD, GATE_ALWAYS,  "GimbalP");
    }

    _cfg.active_model = 0;
    _arm_guard_locked = true;
}

void ModelStore::begin() {
    resetAllDefaults();
    // Mounts existing 1.375 MB data partition (formats on very first boot only).
    // Completely untouched by USB firmware uploads and OTA app0/app1 updates.
    _fs_ok = LittleFS.begin(true);
    if (!_fs_ok) return;

    if (!LittleFS.exists(MODELS_DIR)) {
        LittleFS.mkdir(MODELS_DIR);
    }
    if (!loadRadio()) {
        saveRadio();
    }
    bool any_used = false;
    for (uint8_t i = 0; i < MAX_MODELS; ++i) {
        if (loadModel(i) && _cfg.models[i].used) {
            any_used = true;
        }
    }
    if (!any_used) {
        seedDefaultModels();
        save();
    }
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
    if (idx != _cfg.active_model) {
        _arm_guard_locked = true;
    }
    _cfg.active_model = idx;
    return true;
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

bool ModelStore::gateOpen(uint8_t gate, const TqiInput &in, int16_t th_norm, const ModelConfig &m) const {
    const int16_t turn_th = static_cast<int16_t>(m.mc3_turn_db) * 10;
    const int16_t rev_th  = -static_cast<int16_t>(m.mc3_rev_db) * 10;
    switch (gate) {
        case GATE_ALWAYS:  return true;
        case GATE_SW_ON:   return in.rocker;
        case GATE_SW_OFF:  return !in.rocker;
        case GATE_TRG_ENG: return (th_norm > turn_th || th_norm < rev_th);
        default:           return true;
    }
}

static int16_t mapMc3Trigger(int16_t th_norm, const ModelConfig &m) {
    const int32_t fwd_th = static_cast<int32_t>(m.mc3_fwd_db) * 10L;
    const int32_t rev_th = static_cast<int32_t>(m.mc3_rev_db) * 10L;
    if (th_norm > fwd_th) {
        const int32_t span = 1000L - fwd_th;
        return (span > 0) ? clamp16(((int32_t)(th_norm - fwd_th) * 1000L) / span, 0, 1000) : 1000;
    }
    if (th_norm < -rev_th) {
        const int32_t span = 1000L - rev_th;
        return (span > 0) ? clamp16(((int32_t)(th_norm + rev_th) * 1000L) / span, -1000, 0) : -1000;
    }
    return 0;
}

void ModelStore::evaluate(const TqiInput &in, bool fresh, MixerOutputs &out, const int16_t mpu_in[6]) {
    bool thr_safe = false;
    out.failsafe = !fresh;
    out.uses_mpu = activeModelUsesMpu();
    const ModelConfig &m = activeModel();

    out.src_norm[SRC_NONE] = 0;
    out.src_norm[SRC_ST]   = fresh ? mapLinear(in.steering, _cfg.cal[0]) : 0;
    out.src_norm[SRC_TH]   = mapThrottle(in.throttle, fresh, thr_safe);
    out.src_norm[SRC_TR]   = fresh ? mapLinear(in.steering_trim, _cfg.cal[2]) : 0;
    out.src_norm[SRC_FN]   = fresh ? mapLinear(in.function_knob, _cfg.cal[3]) : 0;
    bool arm_blocked = false;
    if (fresh && m.used && m.arm_guard && _arm_guard_locked) {
        if (!in.rocker) {
            _arm_guard_locked = false;
        } else {
            arm_blocked = true;
        }
    }
    out.src_norm[SRC_SW]   = (fresh && in.rocker && !arm_blocked) ? 1000 : -1000;
    out.arm_blocked        = arm_blocked;
    out.src_norm[SRC_MAX]  = 1000;
    // Live fused MPU-6050 DJI-style motion controller sources:
    //   [0]=ROLL, [1]=PITCH, [2]=YAW_RATE (world-Z gravity-aligned), [3..5]=GX/GY/GZ
    for (uint8_t i = 0; i < 6; ++i) {
        out.src_norm[SRC_MPU_X + i] = mpu_in ? mpu_in[i] : 0;
    }
    out.src_norm[SRC_MC3_FWD] = thr_safe ? mapMc3Trigger(out.src_norm[SRC_TH], m) : 0;

    out.thr_mode = _thr_mode;
    out.thr_safe = thr_safe;

    int32_t acc[NUM_OUTPUT_CH] = {0};
    out.max_ch      = maxChannelsFor(m);
    out.tx_suppress = !fresh; // No Pulses on link loss -> RX runs its own failsafe

    if (fresh && m.used) {
        uint8_t count = (m.mix_count <= MAX_MIXES) ? m.mix_count : MAX_MIXES;
        for (uint8_t i = 0; i < count; ++i) {
            const MixLine &ml = m.mixes[i];
            if (ml.ch >= out.max_ch || ml.src >= SRC_COUNT) continue;
            if (!gateOpen(ml.gate, in, out.src_norm[SRC_TH], m)) continue;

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
