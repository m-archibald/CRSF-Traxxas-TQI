#include "mpu6050.h"
#include <Wire.h>
#include <math.h>

namespace {
constexpr uint8_t REG_SMPLRT_DIV   = 0x19;
constexpr uint8_t REG_CONFIG       = 0x1A;
constexpr uint8_t REG_GYRO_CONFIG  = 0x1B;
constexpr uint8_t REG_ACCEL_CONFIG = 0x1C;
constexpr uint8_t REG_INT_PIN_CFG  = 0x37;
constexpr uint8_t REG_INT_ENABLE   = 0x38;
constexpr uint8_t REG_ACCEL_XOUT_H = 0x3B;
constexpr uint8_t REG_PWR_MGMT_1   = 0x6B;
constexpr uint8_t REG_WHO_AM_I     = 0x75;

constexpr float ACCEL_LSB_PER_G    = 8192.0f;  // +/-4g
constexpr float GYRO_LSB_PER_DPS   = 65.5f;    // +/-500 deg/s
constexpr float RAD_TO_DEG_F       = 57.2957795f;
constexpr float DEG_TO_RAD_F       = 0.0174532925f;

volatile uint8_t g_mpu_drdy = 0;
void IRAM_ATTR mpuIntIsr() {
    g_mpu_drdy = 1;
}
} // namespace

bool Mpu6050::writeReg(uint8_t reg, uint8_t val) {
    Wire.beginTransmission(_r.addr);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
}

bool Mpu6050::readBytes(uint8_t reg, uint8_t *buf, uint8_t len) {
    Wire.beginTransmission(_r.addr);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(_r.addr, len) != len) return false;
    for (uint8_t i = 0; i < len; ++i) buf[i] = Wire.read();
    return true;
}

void Mpu6050::scanI2c(Print &out) {
    out.print(F("I2C scan:"));
    int found = 0;
    for (uint8_t addr = 0x08; addr < 0x78; ++addr) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            out.printf(" 0x%02X", addr);
            found++;
        }
    }
    if (!found) out.print(F(" (none)"));
    out.println();
}

bool Mpu6050::begin(int int_pin) {
    _int_pin = int_pin;
    _r = {};
    _seeded = false;

    const uint8_t addrs[2] = { 0x68, 0x69 };
    for (uint8_t a : addrs) {
        _r.addr = a;
        uint8_t who = 0;
        if (readBytes(REG_WHO_AM_I, &who, 1) && (who == 0x68 || who == 0x70 || who == 0x72 || who == 0x98)) {
            _r.who_am_i = who;
            _r.present = true;
            break;
        }
    }
    if (!_r.present) {
        return false;
    }

    // Wake up with PLL X-gyro clock, 200 Hz sample rate, 42 Hz DLPF, +/-4g, +/-500 dps
    writeReg(REG_PWR_MGMT_1, 0x01);
    delay(10);
    writeReg(REG_CONFIG, 0x03);       // DLPF ~42 Hz (clean anti-vibration filtering)
    writeReg(REG_SMPLRT_DIV, 4);      // 1 kHz / (1 + 4) = 200 Hz
    writeReg(REG_GYRO_CONFIG, 0x08);  // +/-500 deg/s
    writeReg(REG_ACCEL_CONFIG, 0x08); // +/-4 g
    writeReg(REG_INT_PIN_CFG, 0x10);  // clear INT on any read
    writeReg(REG_INT_ENABLE, 0x01);   // DATA_RDY interrupt

    pinMode(_int_pin, INPUT);
    attachInterrupt(digitalPinToInterrupt(_int_pin), mpuIntIsr, RISING);
    _last_us = micros();
    return true;
}

float Mpu6050::pickAxis(const float v[3], int8_t map) {
    int idx = (map < 0 ? -map : map) - 1;
    if (idx < 0 || idx > 2) return 0.0f;
    return (map < 0) ? -v[idx] : v[idx];
}

int16_t Mpu6050::mapDeadband(float val, float db, float full) {
    if (full <= db) return 0;
    float av = fabsf(val);
    if (av <= db) return 0;
    float norm = (av - db) / (full - db);
    if (norm > 1.0f) norm = 1.0f;
    int32_t out = static_cast<int32_t>(norm * 1000.0f + 0.5f);
    return static_cast<int16_t>(val < 0.0f ? -out : out);
}

bool Mpu6050::calibrateGyro(MpuCal &cal, uint8_t samples) {
    if (!_r.present || samples == 0) return false;
    float sx = 0, sy = 0, sz = 0;
    uint8_t got = 0;
    uint8_t raw[14];
    for (uint8_t i = 0; i < samples; ++i) {
        if (readBytes(REG_ACCEL_XOUT_H, raw, 14)) {
            int16_t gx = static_cast<int16_t>((uint16_t(raw[8])  << 8) | raw[9]);
            int16_t gy = static_cast<int16_t>((uint16_t(raw[10]) << 8) | raw[11]);
            int16_t gz = static_cast<int16_t>((uint16_t(raw[12]) << 8) | raw[13]);
            sx += gx / GYRO_LSB_PER_DPS;
            sy += gy / GYRO_LSB_PER_DPS;
            sz += gz / GYRO_LSB_PER_DPS;
            got++;
        }
        delay(5);
    }
    if (!got) return false;
    cal.gyro_bias[0] = sx / got;
    cal.gyro_bias[1] = sy / got;
    cal.gyro_bias[2] = sz / got;
    return true;
}

void Mpu6050::update(const MpuCal &cal) {
    if (!_r.present) return;

    const uint32_t now_us = micros();
    const bool drdy = (g_mpu_drdy != 0);
    if (!drdy && (now_us - _last_us < SAMPLE_US)) {
        return;
    }
    if (drdy) {
        g_mpu_drdy = 0;
        _r.int_seen = true;
    }

    uint8_t raw[14];
    if (!readBytes(REG_ACCEL_XOUT_H, raw, 14)) {
        return;
    }

    float dt = static_cast<float>(now_us - _last_us) * 1e-6f;
    _last_us = now_us;
    if (dt <= 0.0f || dt > 0.1f) dt = 0.005f;

    const int16_t ax_r = static_cast<int16_t>((uint16_t(raw[0])  << 8) | raw[1]);
    const int16_t ay_r = static_cast<int16_t>((uint16_t(raw[2])  << 8) | raw[3]);
    const int16_t az_r = static_cast<int16_t>((uint16_t(raw[4])  << 8) | raw[5]);
    const int16_t tp_r = static_cast<int16_t>((uint16_t(raw[6])  << 8) | raw[7]);
    const int16_t gx_r = static_cast<int16_t>((uint16_t(raw[8])  << 8) | raw[9]);
    const int16_t gy_r = static_cast<int16_t>((uint16_t(raw[10]) << 8) | raw[11]);
    const int16_t gz_r = static_cast<int16_t>((uint16_t(raw[12]) << 8) | raw[13]);

    _r.ax_g   = ax_r / ACCEL_LSB_PER_G;
    _r.ay_g   = ay_r / ACCEL_LSB_PER_G;
    _r.az_g   = az_r / ACCEL_LSB_PER_G;
    _r.temp_c = (tp_r / 340.0f) + 36.53f;
    _r.gx_dps = (gx_r / GYRO_LSB_PER_DPS) - cal.gyro_bias[0];
    _r.gy_dps = (gy_r / GYRO_LSB_PER_DPS) - cal.gyro_bias[1];
    _r.gz_dps = (gz_r / GYRO_LSB_PER_DPS) - cal.gyro_bias[2];

    // Map CHIP frame -> RADIO frame (+X=Forward, +Y=Right, +Z=Up)
    const float a_chip[3] = { _r.ax_g, _r.ay_g, _r.az_g };
    const float g_chip[3] = { _r.gx_dps, _r.gy_dps, _r.gz_dps };
    float a[3] = {
        pickAxis(a_chip, cal.axis_fwd),
        pickAxis(a_chip, cal.axis_right),
        pickAxis(a_chip, cal.axis_up)
    };
    float g[3] = {
        pickAxis(g_chip, cal.axis_fwd),
        pickAxis(g_chip, cal.axis_right),
        pickAxis(g_chip, cal.axis_up)
    };

    // Normalize accelerometer vector when magnitude is close to 1g (ignore shakes/accels)
    const float amag = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (!_seeded && amag > 0.2f) {
        _g_est[0] = a[0] / amag;
        _g_est[1] = a[1] / amag;
        _g_est[2] = a[2] / amag;
        _seeded = true;
    }

    // Rotate estimated gravity vector in body frame by -omega * dt
    const float wx = g[0] * DEG_TO_RAD_F;
    const float wy = g[1] * DEG_TO_RAD_F;
    const float wz = g[2] * DEG_TO_RAD_F;
    float gx_p = _g_est[0] + (wz * _g_est[1] - wy * _g_est[2]) * dt;
    float gy_p = _g_est[1] + (wx * _g_est[2] - wz * _g_est[0]) * dt;
    float gz_p = _g_est[2] + (wy * _g_est[0] - wx * _g_est[1]) * dt;

    // Complementary fusion: trust gyro fast (0.98), gently pull toward accel when near 1g
    if (amag > 0.65f && amag < 1.35f) {
        const float alpha = 0.02f;
        gx_p = gx_p * (1.0f - alpha) + (a[0] / amag) * alpha;
        gy_p = gy_p * (1.0f - alpha) + (a[1] / amag) * alpha;
        gz_p = gz_p * (1.0f - alpha) + (a[2] / amag) * alpha;
    }
    const float gnorm = sqrtf(gx_p * gx_p + gy_p * gy_p + gz_p * gz_p);
    if (gnorm > 0.1f) {
        _g_est[0] = gx_p / gnorm;
        _g_est[1] = gy_p / gnorm;
        _g_est[2] = gz_p / gnorm;
    }

    // Fused tilt angles (in RADIO frame, deg):
    //   when level: _g_est = (0, 0, +1) (reaction to gravity points UP)
    //   roll  (+ = tilted RIGHT -> gravity reaction leans LEFT, -Y)
    //   pitch (+ = nose UP      -> gravity reaction leans BACK, -X)
    _r.roll_deg      = atan2f(-_g_est[1], _g_est[2]) * RAD_TO_DEG_F;
    _r.pitch_deg     = atan2f(-_g_est[0], sqrtf(_g_est[1] * _g_est[1] + _g_est[2] * _g_est[2])) * RAD_TO_DEG_F;
    _r.rel_roll_deg  = _r.roll_deg  - cal.neutral_roll_deg;
    _r.rel_pitch_deg = _r.pitch_deg - cal.neutral_pitch_deg;

    // DJI Motion Controller secret sauce:
    // Project body gyro onto world-VERTICAL (gravity) unit vector -> pure drift-free turn rate!
    // Sign: right-hand rule around +Z (UP) is CCW (left), so negate for + = turn RIGHT.
    _r.world_yaw_dps = -(g[0] * _g_est[0] + g[1] * _g_est[1] + g[2] * _g_est[2]);

    // Normalized mixer outputs (-1000..+1000)
    _r.norm_roll     = mapDeadband(_r.rel_roll_deg,  cal.tilt_deadband_deg, cal.tilt_full_deg);
    _r.norm_pitch    = mapDeadband(_r.rel_pitch_deg, cal.tilt_deadband_deg, cal.tilt_full_deg);
    _r.norm_yaw_rate = mapDeadband(_r.world_yaw_dps, cal.yaw_deadband_dps,  cal.yaw_full_dps);
    _r.norm_gx       = mapDeadband(g[0], cal.yaw_deadband_dps, cal.yaw_full_dps);
    _r.norm_gy       = mapDeadband(g[1], cal.yaw_deadband_dps, cal.yaw_full_dps);
    _r.norm_gz       = mapDeadband(g[2], cal.yaw_deadband_dps, cal.yaw_full_dps);
}
