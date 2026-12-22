#pragma once

#include <stdint.h>
#include "tqi_uart.h"
#include "mpu6050.h"

/* ── EdgeTX-inspired model & mixer limits ───────────────────────────────── */
static constexpr uint8_t  MAX_MODELS     = 8;
static constexpr uint8_t  MAX_MIXES      = 24;
static constexpr uint8_t  MAX_STM8_MIXES = 16;
static constexpr uint8_t  NUM_OUTPUT_CH  = 16;
static constexpr uint8_t  NUM_ANALOG_IN  = 4;
static constexpr uint8_t  MODEL_NAME_LEN = 20;
static constexpr uint8_t  MIX_NAME_LEN   = 12;
static constexpr uint8_t  WIFI_SSID_LEN  = 33;
static constexpr uint8_t  WIFI_PASS_LEN  = 65;
static constexpr uint8_t  WIFI_HOST_LEN  = 24;
static constexpr const char *TQI_ESP_FW_VERSION = "1.1.0";

enum MixSrc : uint8_t {
    SRC_NONE   = 0,
    SRC_ST     = 1,  // Steering pot (PB0)
    SRC_TH     = 2,  // Throttle pot (PB2, 50/50 & 70/30 safe)
    SRC_TR     = 3,  // Steering trim pot (PB1)
    SRC_FN     = 4,  // Function knob (PB3)
    SRC_SW     = 5,  // Rocker switch (PB6: -100% / +100%)
    SRC_MAX    = 6,  // Fixed +100%
    // MPU-6050 hooks (not sampled yet — return 0 until IMU driver is added)
    SRC_MPU_X  = 7,
    SRC_MPU_Y  = 8,
    SRC_MPU_Z  = 9,
    SRC_MPU_GX = 10,
    SRC_MPU_GY = 11,
    SRC_MPU_GZ = 12,
    SRC_MC3_FWD = 13, // 70/30 trigger -> full-strength rev, hover deadband, smooth fwd ramp
    SRC_COUNT  = 14,
};

enum ModelModule : uint8_t {
    MOD_NONE          = 0, // RF disabled / scanner only
    MOD_TRAXXAS_CYRF  = 1, // Internal CYRF6936 (Traxxas TQ2=6ch / TQ1=4ch / TQi=6ch)
    MOD_ELRS_MLRS     = 2, // External ExpressLRS / mLRS (CRSF, 16ch)
};

enum MixOp : uint8_t {
    OP_ADD     = 0, // Add to channel accumulator
    OP_MULT    = 1, // Multiply current channel value by (src * weight)
    OP_REPLACE = 2, // Replace channel value
};

enum MixGate : uint8_t {
    GATE_ALWAYS   = 0,
    GATE_SW_ON    = 1,
    GATE_SW_OFF   = 2,
    GATE_TRG_ENG  = 3, // MC3 trigger engaged (light pull >5% or rev push <-8%)
};

struct InputCal {
    uint16_t min_raw;
    uint16_t mid_raw;
    uint16_t max_raw;
    uint8_t  deadband;
};

struct ThrottleCal {
    uint16_t full_fwd;     // low voltage on TQi (~39)
    uint16_t full_rev;     // high voltage (~950)
    uint16_t mid_50_50;    // ~549
    uint16_t mid_70_30;    // ~751
    uint16_t window;       // +/- tolerance around neutral
    uint8_t  deadband;
};

struct MixLine {
    uint8_t ch;            // 0..7 (CH1..CH8)
    uint8_t src;           // MixSrc
    int8_t  weight;        // -100..+100 (%)
    int8_t  offset;        // -100..+100 (%)
    int8_t  expo;          // -100..+100 (%)
    uint8_t op;            // MixOp
    uint8_t gate;          // MixGate
    char    name[MIX_NAME_LEN];
};

struct ModelConfig {
    uint8_t  used;                   // 0 = empty slot, 1 = configured
    char     name[MODEL_NAME_LEN];
    uint8_t  module_type;            // ModelModule
    uint8_t  rf_subproto;            // 0=TQ2, 1=TQ1 (for MOD_TRAXXAS_CYRF)
    uint8_t  rf_rx_num;              // 0..15 Receiver Match ID
    uint8_t  stm_telem_div;          // 1 = full ~8.3kHz, 80 = ~100Hz (RF priority)
    uint8_t  crsf_baud_idx;          // 0=115200, 1=400000, 2=921600 (MOD_ELRS_MLRS)
    uint16_t crsf_rate_hz;           // 50..1000 Hz packet rate (MOD_ELRS_MLRS)
    uint8_t  crsf_phase_lock;        // 0/1 EdgeTX 0x3A/0x10 OPENTX_SYNC phase lock
    uint8_t  mc3_rev_db;             // % reverse push threshold (default 8)
    uint8_t  mc3_turn_db;            // % light pull threshold to unlock TRG gate (default 5)
    uint8_t  mc3_fwd_db;             // % forward pull threshold before pitch ramps (default 25)
    uint8_t  arm_guard;              // 1 = block ROCKER ON at boot / model switch until cycled OFF
    uint8_t  mix_count;
    MixLine  mixes[MAX_MIXES];
    int16_t  subtrim[NUM_OUTPUT_CH]; // -250..+250 us
    uint16_t ch_min[NUM_OUTPUT_CH];  // 800..1500 us
    uint16_t ch_max[NUM_OUTPUT_CH];  // 1500..2200 us
    uint8_t  ch_rev[NUM_OUTPUT_CH];  // 0/1 final output invert
};

struct RadioConfig {
    uint32_t    magic;
    uint8_t     version;
    uint8_t     active_model;
    uint8_t     wifi_tx_power_quarter_dbm; // 34=8.5dBm .. 78=19.5dBm
    char        wifi_ssid[WIFI_SSID_LEN];  // Home Wi-Fi SSID (empty = AP only)
    char        wifi_pass[WIFI_PASS_LEN];  // Home Wi-Fi password
    char        wifi_host[WIFI_HOST_LEN];  // mDNS hostname (default "tqi")
    uint16_t    vbat_warn_mv;              // 2S low-bat warning threshold (default 6800 mV)
    uint16_t    vbat_crit_mv;              // 2S critical threshold (default 6400 mV)
    uint16_t    vbat_scale_pm;             // Divider calibration permille (default 1000 = 1.000x)
    uint8_t     oled_height;               // 32 (half-height default) or 64
    uint8_t     oled_flip;                 // 1 = 180 deg upside-down (default), 0 = normal
    MpuCal      mpu;                       // MPU-6050 axis map, gyro bias & neutral grip pose
    InputCal    cal[NUM_ANALOG_IN];
    ThrottleCal thr_cal;
    ModelConfig models[MAX_MODELS];
};

enum ThrMode : uint8_t {
    THR_MODE_UNKNOWN = 0,
    THR_MODE_50_50   = 1,
    THR_MODE_70_30   = 2,
};

struct MixerOutputs {
    int16_t ch_norm[NUM_OUTPUT_CH]; // -1000..+1000
    int16_t ch_us[NUM_OUTPUT_CH];   // 1000..2000 us
    int16_t src_norm[SRC_COUNT];    // normalized sources incl. MPU hooks
    uint8_t thr_mode;
    uint8_t max_ch;                 // Active channel limit for current module
    bool    thr_safe;
    bool    failsafe;
    bool    tx_suppress;            // true when !fresh (No Pulses -> RX failsafe)
    bool    arm_blocked;            // true when arm_guard is holding ROCKER off
    bool    uses_mpu;               // true if active model references SRC_MPU_*
};

class ModelStore {
public:
    void begin();
    bool save();
    bool saveRadio();
    bool saveModel(uint8_t idx);
    void resetAllDefaults();
    void seedDefaultModels();
    void clearModel(uint8_t idx);
    bool createModel(uint8_t idx, const char *name);
    bool duplicateModel(uint8_t src_idx, uint8_t dst_idx);

    size_t fsUsedBytes() const;
    size_t fsTotalBytes() const;
    bool   fsReady() const { return _fs_ok; }

    void evaluate(const TqiInput &in, bool fresh, MixerOutputs &out, const int16_t mpu_in[6] = nullptr);
    void syncCalToStm8(TqiUart &uart) const;
    void syncToStm8(TqiUart &uart) const;
    bool activeModelUsesMpu() const;
    uint8_t activeMaxChannels() const;
    static uint8_t maxChannelsFor(const ModelConfig &m);

    RadioConfig       &cfg()       { return _cfg; }
    const RadioConfig &cfg() const { return _cfg; }
    ModelConfig       &activeModel()       { return _cfg.models[_cfg.active_model]; }
    const ModelConfig &activeModel() const { return _cfg.models[_cfg.active_model]; }
    uint8_t activeIndex() const { return _cfg.active_model; }
    bool setActiveModel(uint8_t idx);
    void rearmArmGuard() { _arm_guard_locked = true; }

    uint8_t detectedThrMode() const { return _thr_mode; }
    void rearmThrottleDetect() { _thr_mode = THR_MODE_UNKNOWN; }

private:
    static void initEmptyModel(ModelConfig &m, uint8_t idx);
    static int16_t applyExpo(int16_t x, int8_t expo);
    static int16_t mapLinear(uint16_t raw, const InputCal &c);
    int16_t mapThrottle(uint16_t raw, bool fresh, bool &safe);
    bool gateOpen(uint8_t gate, const TqiInput &in, int16_t th_norm, const ModelConfig &m) const;

    static bool writeAtomic(const char *path, const String &content);
    bool loadRadio();
    bool loadModel(uint8_t idx);

    RadioConfig _cfg;
    uint8_t     _thr_mode         = THR_MODE_UNKNOWN;
    bool        _arm_guard_locked = true;
    bool        _fs_ok            = false;
};
