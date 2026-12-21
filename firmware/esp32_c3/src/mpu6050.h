#pragma once

#include <Arduino.h>
#include <stdint.h>

/* ── MPU-6050 6-DOF IMU Driver + Complementary Orientation & DJI-style Fusion */
// Shares I2C bus with SSD1306 OLED (SDA=GPIO6, SCL=GPIO5, 400 kHz).
// Optional DRDY interrupt on GPIO7 (falls back seamlessly to polling if unwired).

struct MpuReading {
    bool    present      = false;
    uint8_t addr         = 0x68;
    uint8_t who_am_i     = 0;
    bool    int_seen     = false;

    // Raw accel (g) & bias-corrected gyro (deg/s) in CHIP frame
    float   ax_g = 0, ay_g = 0, az_g = 0;
    float   gx_dps = 0, gy_dps = 0, gz_dps = 0;
    float   temp_c = 0;

    // Fused orientation in RADIO frame (degrees):
    //   roll  (+ = tilted RIGHT)
    //   pitch (+ = nose UP)
    float   roll_deg     = 0;
    float   pitch_deg    = 0;
    float   rel_roll_deg = 0;  // relative to calibrated neutral grip pose
    float   rel_pitch_deg = 0;

    // Gravity-aligned world-Z yaw rate (deg/s, + = turn RIGHT) — drift-free!
    float   world_yaw_dps = 0;

    // Normalized mixer outputs (-1000..+1000) after deadband & scaling
    int16_t norm_roll     = 0; // DJI bank/roll tilt (relative to neutral)
    int16_t norm_pitch    = 0; // DJI pitch tilt (relative to neutral)
    int16_t norm_yaw_rate = 0; // DJI gravity-aligned pan/turn rate
    int16_t norm_gx       = 0; // body X rate (radio-mapped)
    int16_t norm_gy       = 0; // body Y rate (radio-mapped)
    int16_t norm_gz       = 0; // body Z rate (radio-mapped)
};

struct MpuCal {
    // Axis remap from chip frame to radio frame:
    //   Radio +X = FORWARD (away from driver)
    //   Radio +Y = RIGHT   (side currently laying on desk!)
    //   Radio +Z = UP      (skyward when held normally)
    // Each entry is signed axis index: +/-1=chip X, +/-2=chip Y, +/-3=chip Z
    int8_t  axis_fwd     =  1;
    int8_t  axis_right   =  2;
    int8_t  axis_up      =  3;
    float   gyro_bias[3] = { 0, 0, 0 }; // chip frame deg/s
    float   neutral_roll_deg  = 0.0f;
    float   neutral_pitch_deg = 0.0f;
    float   tilt_full_deg     = 40.0f;  // +/- deg -> +/- 100%
    float   tilt_deadband_deg = 2.5f;
    float   yaw_full_dps      = 120.0f; // +/- deg/s -> +/- 100%
    float   yaw_deadband_dps  = 6.0f;
};

class Mpu6050 {
public:
    static constexpr int      PIN_INT     = 7;
    static constexpr uint32_t SAMPLE_US   = 5000; // 200 Hz fusion loop

    bool begin(int int_pin = PIN_INT);
    void update(const MpuCal &cal);
    bool isPresent() const { return _r.present; }
    const MpuReading &reading() const { return _r; }

    // Blocking ~250 ms gyro zero-bias calibration (radio must sit still)
    bool calibrateGyro(MpuCal &cal, uint8_t samples = 50);

    // Quick I2C scan helper (returns bitmask or prints via Serial)
    static void scanI2c(Print &out);

private:
    bool writeReg(uint8_t reg, uint8_t val);
    bool readBytes(uint8_t reg, uint8_t *buf, uint8_t len);
    static float pickAxis(const float v[3], int8_t map);
    static int16_t mapDeadband(float val, float db, float full);

    MpuReading _r{};
    int        _int_pin   = PIN_INT;
    uint32_t   _last_us   = 0;
    bool       _seeded    = false;
    float      _g_est[3]  = { 0, 0, 1 }; // filtered unit gravity vector in RADIO frame
};
