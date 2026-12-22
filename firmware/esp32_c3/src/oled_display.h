#pragma once

#include <Arduino.h>
#include <stdint.h>
#include "oled_ui.h"

/* ── Lightweight SSD1306 I2C driver (GPIO6=SDA, GPIO5=SCL, zero bloat) ──── */
class OledDisplay {
public:
    static constexpr int      PIN_SDA    = 6;
    static constexpr int      PIN_SCL    = 5;
    static constexpr uint32_t REFRESH_MS = 60; // ~16.7 Hz

    bool begin(uint8_t height = 32, bool flip_180 = true);
    void configure(uint8_t height, bool flip_180);
    bool isPresent() const { return _present; }
    uint8_t address() const { return _addr; }
    uint8_t height() const { return _h; }
    bool isFlipped() const { return _flip; }

    // Runs UI state machine + pushes framebuffer if refresh interval elapsed.
    // Returns loaded model index (0..7) if user long-pressed SET in Models menu, else -1.
    // Sets *bind_toggle=true if user long-pressed SET on Traxxas RF telemetry screen.
    // Sets *imu_neutral_req=true if user long-pressed SET on SYS screen.
    int8_t update(const OledState &st, bool *bind_toggle = nullptr, bool *imu_neutral_req = nullptr);

private:
    bool probeAddr(uint8_t addr);
    void sendCmd(uint8_t cmd);
    void initPanel();
    void flush();

    OledUi   _ui;
    bool     _present = false;
    uint8_t  _addr    = 0x3C;
    uint8_t  _h       = 32;
    bool     _flip    = true;
    uint32_t _last_ms = 0;
};
