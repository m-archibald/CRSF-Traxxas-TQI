#include "oled_display.h"
#include <Wire.h>

bool OledDisplay::probeAddr(uint8_t addr) {
    Wire.beginTransmission(addr);
    return Wire.endTransmission() == 0;
}

void OledDisplay::sendCmd(uint8_t cmd) {
    Wire.beginTransmission(_addr);
    Wire.write(0x00); // control byte: command
    Wire.write(cmd);
    Wire.endTransmission();
}

void OledDisplay::initPanel() {
    const uint8_t mux = (_h == 64) ? 0x3F : 0x1F;
    const uint8_t com_pins = (_h == 64) ? 0x12 : 0x02;

    sendCmd(0xAE); // Display OFF
    sendCmd(0xD5); sendCmd(0x80); // Clock divide
    sendCmd(0xA8); sendCmd(mux);  // Multiplex ratio (32 or 64)
    sendCmd(0xD3); sendCmd(0x00); // Display offset
    sendCmd(0x40);                // Start line = 0
    sendCmd(0x8D); sendCmd(0x14); // Enable charge pump
    sendCmd(0x20); sendCmd(0x00); // Horizontal addressing mode
    // Hardware 180-degree rotation (upside-down mount = 0xA0 / 0xC0)
    sendCmd(_flip ? 0xA0 : 0xA1); // Segment remap
    sendCmd(_flip ? 0xC0 : 0xC8); // COM scan direction
    sendCmd(0xDA); sendCmd(com_pins);
    sendCmd(0x81); sendCmd((_h == 64) ? 0xCF : 0x8F); // Contrast
    sendCmd(0xD9); sendCmd(0xF1); // Pre-charge
    sendCmd(0xDB); sendCmd(0x40); // VCOMH
    sendCmd(0xA4);                // Resume RAM display
    sendCmd(0xA6);                // Normal (non-inverted)
    sendCmd(0x2E);                // Deactivate scroll
    sendCmd(0xAF);                // Display ON
}

bool OledDisplay::begin(uint8_t height, bool flip_180) {
    _h = (height >= 64) ? 64 : 32;
    _flip = flip_180;
    _ui.reset();

    Wire.begin(PIN_SDA, PIN_SCL);
    Wire.setClock(400000);
    Wire.setTimeOut(20);

    if (probeAddr(0x3C)) {
        _addr = 0x3C;
        _present = true;
    } else if (probeAddr(0x3D)) {
        _addr = 0x3D;
        _present = true;
    } else {
        _present = false;
        return false;
    }

    initPanel();
    return true;
}

void OledDisplay::configure(uint8_t height, bool flip_180) {
    const uint8_t nh = (height >= 64) ? 64 : 32;
    if (nh == _h && flip_180 == _flip) return;
    _h = nh;
    _flip = flip_180;
    if (_present) {
        initPanel();
    }
}

void OledDisplay::flush() {
    if (!_present) return;
    const uint8_t pages = (_h == 64) ? 8 : 4;
    sendCmd(0x21); sendCmd(0); sendCmd(127);
    sendCmd(0x22); sendCmd(0); sendCmd(static_cast<uint8_t>(pages - 1));

    const uint8_t *fb = _ui.framebuffer();
    const size_t total = static_cast<size_t>(pages) * 128;
    for (size_t off = 0; off < total; off += 16) {
        Wire.beginTransmission(_addr);
        Wire.write(0x40); // control byte: GDDRAM data
        Wire.write(fb + off, 16);
        Wire.endTransmission();
    }
}

int8_t OledDisplay::update(const OledState &st, bool *bind_toggle, bool *imu_neutral_req) {
    if (bind_toggle) *bind_toggle = false;
    if (imu_neutral_req) *imu_neutral_req = false;
    const uint32_t now = st.now_ms;
    if (now - _last_ms < REFRESH_MS) {
        return -1;
    }
    _last_ms = now;

    int8_t sel = -1;
    _ui.update(st, &sel, bind_toggle, imu_neutral_req);
    if (_present) {
        flush();
    }
    return sel;
}
