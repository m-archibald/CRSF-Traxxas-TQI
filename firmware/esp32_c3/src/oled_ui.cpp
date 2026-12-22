#include "oled_ui.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
// Clean 5x7 ASCII font (columns LSB=top, codes 0x20..0x7E)
static const uint8_t FONT5X7[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x08,0x2A,0x1C,0x2A,0x08}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x00,0x08,0x14,0x22,0x41}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x41,0x22,0x14,0x08,0x00}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x41,0x51,0x32}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x04,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x7F,0x20,0x18,0x20,0x7F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x03,0x04,0x78,0x04,0x03}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x00,0x7F,0x41,0x41}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x41,0x41,0x7F,0x00,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a'
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x08,0x14,0x54,0x54,0x3C}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x00,0x7F,0x10,0x28,0x44}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x08,0x08,0x2A,0x1C,0x08}, // '~'
};

// Ultra-compact 3x5 uppercase/digit glyphs (3 columns, LSB=top) for dense 128x32 badges
const uint8_t *miniGlyph(char c) {
    static const uint8_t sp[3] = {0x00,0x00,0x00};
    static const uint8_t dg[10][3] = {
        {0x1F,0x11,0x1F}, {0x12,0x1F,0x10}, {0x1D,0x15,0x17}, {0x15,0x15,0x1F}, {0x07,0x04,0x1F},
        {0x17,0x15,0x1D}, {0x1F,0x15,0x1D}, {0x01,0x01,0x1F}, {0x1F,0x15,0x1F}, {0x17,0x15,0x1F}
    };
    static const uint8_t al[26][3] = {
        {0x1E,0x05,0x1E}, {0x1F,0x15,0x0A}, {0x1F,0x11,0x11}, {0x1F,0x11,0x0E}, {0x1F,0x15,0x11},
        {0x1F,0x05,0x01}, {0x1F,0x11,0x1D}, {0x1F,0x04,0x1F}, {0x11,0x1F,0x11}, {0x08,0x10,0x1F},
        {0x1F,0x04,0x1B}, {0x1F,0x10,0x10}, {0x1F,0x02,0x1F}, {0x1F,0x06,0x1F}, {0x1F,0x11,0x1F},
        {0x1F,0x05,0x07}, {0x0F,0x09,0x1F}, {0x1F,0x0D,0x16}, {0x17,0x15,0x1D}, {0x01,0x1F,0x01},
        {0x1F,0x10,0x1F}, {0x0F,0x10,0x0F}, {0x1F,0x08,0x1F}, {0x1B,0x04,0x1B}, {0x03,0x1C,0x03},
        {0x19,0x15,0x13}
    };
    static const uint8_t dot[3] = {0x10,0x00,0x00};
    static const uint8_t pct[3] = {0x19,0x04,0x13};
    static const uint8_t dsh[3] = {0x04,0x04,0x04};
    static const uint8_t sls[3] = {0x18,0x04,0x03};
    static const uint8_t col[3] = {0x0A,0x00,0x00};
    static const uint8_t pls[3] = {0x04,0x0E,0x04};
    static const uint8_t exc[3] = {0x00,0x17,0x00};
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c >= '0' && c <= '9') return dg[c - '0'];
    if (c >= 'A' && c <= 'Z') return al[c - 'A'];
    if (c == '.') return dot;
    if (c == '%') return pct;
    if (c == '-') return dsh;
    if (c == '/') return sls;
    if (c == ':') return col;
    if (c == '+') return pls;
    if (c == '!') return exc;
    return sp;
}

const char *modShort(const OledModelSummary &m) {
    if (!m.used) return "---";
    if (m.module_type == 1) {
        return (m.rf_subproto == 1) ? "TQ1" : ((m.rf_subproto == 2) ? "TQi" : "TQ2");
    }
    if (m.module_type == 2) return "ELRS";
    return "OFF";
}
} // namespace

void OledUi::reset() {
    memset(_fb, 0, sizeof(_fb));
    _screen = OLED_SCR_HOME;
    _telem_page = OLED_TP_LINK;
    _cursor = 0;
    _scroll = 0;
    _alert_showing = false;
    _snooze_until_ms = 0;
    _imu_zero_until_ms = 0;
    _menu_btn = {};
    _set_btn  = {};
}

void OledUi::setScreen(uint8_t scr) {
    if (scr < OLED_SCR_COUNT) _screen = scr;
}

void OledUi::setTelemPage(uint8_t tp) {
    if (tp < OLED_TP_COUNT) _telem_page = tp;
}

void OledUi::pollBtn(BtnTracker &b, uint8_t raw, uint32_t now, bool &short_ev, bool &long_ev) {
    short_ev = false;
    long_ev  = false;
    if (raw) {
        if (!b.down) {
            b.down = 1;
            b.long_sent = 0;
            b.down_ms = now;
        } else if (!b.long_sent && (now - b.down_ms >= LONG_MS)) {
            b.long_sent = 1;
            long_ev = true;
        }
    } else if (b.down) {
        b.down = 0;
        if (!b.long_sent) {
            short_ev = true;
        }
    }
}

void OledUi::handleButtons(const OledState &st, int8_t *selected_model,
                           bool *bind_toggle, bool *imu_neutral_req) {
    bool m_short = false, m_long = false;
    bool s_short = false, s_long = false;
    pollBtn(_menu_btn, st.btn_menu, st.now_ms, m_short, m_long);
    pollBtn(_set_btn,  st.btn_set,  st.now_ms, s_short, s_long);

    // If low-battery overlay is active, either button snoozes it cleanly
    const bool bat_alert = (!st.bat_usb) && (st.bat_crit || st.bat_warn);
    const bool snoozed = bat_alert && (static_cast<int32_t>(st.now_ms - _snooze_until_ms) < 0);
    _alert_showing = bat_alert && !snoozed;

    if (_alert_showing && (m_short || s_short || m_long || s_long)) {
        _snooze_until_ms = st.now_ms + (st.bat_crit ? SNOOZE_CRIT_MS : SNOOZE_WARN_MS);
        _alert_showing = false;
        return;
    }

    if (m_long) {
        // EdgeTX-style long press returns to HOME (or jumps straight to MODELS from HOME)
        _screen = (_screen == OLED_SCR_HOME) ? OLED_SCR_MODELS : OLED_SCR_HOME;
        if (_screen == OLED_SCR_MODELS) _cursor = st.active_model & 7;
        return;
    }
    if (m_short) {
        _screen = static_cast<uint8_t>((_screen + 1) % OLED_SCR_COUNT);
        if (_screen == OLED_SCR_MODELS) _cursor = st.active_model & 7;
        return;
    }

    if (_screen == OLED_SCR_MODELS) {
        if (s_short) {
            _cursor = static_cast<uint8_t>((_cursor + 1) & 7);
        } else if (s_long) {
            if (selected_model) *selected_model = static_cast<int8_t>(_cursor);
            _screen = OLED_SCR_HOME;
        }
    } else if (_screen == OLED_SCR_TELEM) {
        const uint8_t mod = st.models[st.active_model & 7].module_type;
        if (mod == 2 && s_short) {
            _telem_page = static_cast<uint8_t>((_telem_page + 1) % OLED_TP_COUNT);
        } else if (mod == 1 && s_long && bind_toggle) {
            *bind_toggle = true;
        }
    } else if (_screen == OLED_SCR_SYS) {
        if (s_long && imu_neutral_req) {
            *imu_neutral_req = true;
            _imu_zero_until_ms = st.now_ms + 1200;
        }
    }
}

void OledUi::update(const OledState &st, int8_t *selected_model,
                    bool *bind_toggle, bool *imu_neutral_req) {
    if (selected_model) *selected_model = -1;
    if (bind_toggle) *bind_toggle = false;
    if (imu_neutral_req) *imu_neutral_req = false;
    _h = (st.height >= 64) ? 64 : 32;

    handleButtons(st, selected_model, bind_toggle, imu_neutral_req);
    clear();

    if (_alert_showing) {
        renderLowBat(st);
        return;
    }

    switch (_screen) {
        case OLED_SCR_HOME:   renderHome(st);   break;
        case OLED_SCR_STICKS: renderSticks(st); break;
        case OLED_SCR_TELEM:  renderTelem(st);  break;
        case OLED_SCR_MODELS: renderModels(st); break;
        case OLED_SCR_SYS:    renderSys(st);    break;
        default:              renderHome(st);   break;
    }
}

/* ── Primitives ─────────────────────────────────────────────────────────── */
void OledUi::clear() {
    memset(_fb, 0, sizeof(_fb));
}

void OledUi::setPixel(int x, int y, bool on) {
    if (x < 0 || x >= WIDTH || y < 0 || y >= _h) return;
    const size_t idx = static_cast<size_t>((y >> 3) * WIDTH + x);
    const uint8_t mask = static_cast<uint8_t>(1U << (y & 7));
    if (on) _fb[idx] |= mask;
    else    _fb[idx] &= static_cast<uint8_t>(~mask);
}

void OledUi::hline(int x, int y, int w, bool on) {
    for (int i = 0; i < w; ++i) setPixel(x + i, y, on);
}

void OledUi::vline(int x, int y, int h, bool on) {
    for (int i = 0; i < h; ++i) setPixel(x, y + i, on);
}

void OledUi::line(int x0, int y0, int x1, int y1, bool on) {
    int dx = abs(x1 - x0), sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0), sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        setPixel(x0, y0, on);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void OledUi::rect(int x, int y, int w, int h, bool on) {
    hline(x, y, w, on);
    hline(x, y + h - 1, w, on);
    vline(x, y, h, on);
    vline(x + w - 1, y, h, on);
}

void OledUi::fillRect(int x, int y, int w, int h, bool on) {
    for (int yy = y; yy < y + h; ++yy) hline(x, yy, w, on);
}

void OledUi::invertRect(int x, int y, int w, int h) {
    for (int yy = y; yy < y + h; ++yy) {
        if (yy < 0 || yy >= _h) continue;
        const size_t base = static_cast<size_t>((yy >> 3) * WIDTH);
        const uint8_t mask = static_cast<uint8_t>(1U << (yy & 7));
        for (int xx = x; xx < x + w; ++xx) {
            if (xx >= 0 && xx < WIDTH) _fb[base + xx] ^= mask;
        }
    }
}

int OledUi::drawChar5x7(int x, int y, char c, bool on) {
    if (c < 0x20 || c > 0x7E) c = '?';
    const uint8_t *g = FONT5X7[c - 0x20];
    for (int col = 0; col < 5; ++col) {
        uint8_t bits = g[col];
        for (int row = 0; row < 7; ++row) {
            if (bits & (1U << row)) setPixel(x + col, y + row, on);
        }
    }
    return 6;
}

int OledUi::drawText(int x, int y, const char *s, bool on, int max_chars) {
    int cx = x;
    int n = 0;
    while (*s && n < max_chars && cx < WIDTH) {
        cx += drawChar5x7(cx, y, *s++, on);
        n++;
    }
    return cx - x;
}

int OledUi::drawTextRight(int right_x, int y, const char *s, bool on) {
    const int w = static_cast<int>(strlen(s)) * 6 - 1;
    return drawText(right_x - w, y, s, on);
}

int OledUi::drawBigText(int x, int y, const char *s, bool on) {
    int cx = x;
    while (*s && cx < WIDTH) {
        char c = *s++;
        if (c < 0x20 || c > 0x7E) c = '?';
        const uint8_t *g = FONT5X7[c - 0x20];
        for (int col = 0; col < 5; ++col) {
            uint8_t bits = g[col];
            for (int row = 0; row < 7; ++row) {
                if (bits & (1U << row)) {
                    fillRect(cx + col * 2, y + row * 2, 2, 2, on);
                }
            }
        }
        cx += 12;
    }
    return cx - x;
}

int OledUi::drawMiniText(int x, int y, const char *s, bool on) {
    int cx = x;
    while (*s && cx < WIDTH) {
        const uint8_t *g = miniGlyph(*s++);
        for (int col = 0; col < 3; ++col) {
            for (int row = 0; row < 5; ++row) {
                if (g[col] & (1U << row)) setPixel(cx + col, y + row, on);
            }
        }
        cx += 4;
    }
    return cx - x;
}

void OledUi::drawBarCenter(int x, int y, int w, int h, int16_t norm) {
    rect(x, y, w, h, true);
    const int mid = x + w / 2;
    vline(mid, y, h, true);
    int n = norm;
    if (n < -1000) n = -1000;
    if (n > 1000)  n = 1000;
    const int half = (w - 4) / 2;
    int len = (n * half) / 1000;
    if (len > 0)      fillRect(mid + 1, y + 2, len, h - 4, true);
    else if (len < 0) fillRect(mid + len, y + 2, -len, h - 4, true);
}

void OledUi::drawBarLeft(int x, int y, int w, int h, int pct) {
    rect(x, y, w, h, true);
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    const int fw = ((w - 4) * pct) / 100;
    if (fw > 0) fillRect(x + 2, y + 2, fw, h - 4, true);
}

void OledUi::drawBattery(int x, int y, uint8_t pct, bool usb, bool warn) {
    // 14x7 EdgeTX-style horizontal battery glyph (drawn inverted inside header!)
    rect(x, y, 12, 7, false);
    fillRect(x + 12, y + 2, 2, 3, false);
    if (usb) {
        // tiny plug bar
        fillRect(x + 3, y + 3, 6, 1, false);
        return;
    }
    if (warn) {
        // empty warning shell with center dot
        fillRect(x + 5, y + 2, 2, 3, false);
        return;
    }
    int bars = (pct + 12) / 25;
    if (bars > 4) bars = 4;
    if (bars < 0) bars = 0;
    for (int i = 0; i < bars; ++i) {
        fillRect(x + 2 + i * 2, y + 2, 1, 3, false);
    }
}

/* ── Shared EdgeTX Inverted Top Header Bar (y = 0..8) ───────────────────── */
void OledUi::renderHeader(const OledState &st, const char *right_override) {
    fillRect(0, 0, WIDTH, 9, true);
    const OledModelSummary &m = st.models[st.active_model & 7];
    char left[20];
    if (right_override) {
        snprintf(left, sizeof(left), "%s", right_override);
        drawText(2, 1, left, false, 14);
    } else {
        char nm[11];
        if (m.used && m.name[0]) {
            strncpy(nm, m.name, 10);
            nm[10] = '\0';
        } else {
            snprintf(nm, sizeof(nm), "Slot %u", static_cast<unsigned>((st.active_model & 7) + 1));
        }
        snprintf(left, sizeof(left), "M%u:%s", static_cast<unsigned>((st.active_model & 7) + 1), nm);
        drawText(2, 1, left, false, 13);
    }

    char vbuf[8];
    if (st.bat_usb) {
        snprintf(vbuf, sizeof(vbuf), "USB");
    } else {
        const unsigned v = st.bat_mv / 1000;
        const unsigned d = (st.bat_mv % 1000) / 100;
        snprintf(vbuf, sizeof(vbuf), "%u.%uV", v, d);
    }
    drawTextRight(111, 1, vbuf, false);
    drawBattery(113, 1, st.bat_pct, st.bat_usb != 0, (st.bat_warn || st.bat_crit));
}

/* ── Screen 0: HOME (Main Flight/Drive View) ────────────────────────────── */
void OledUi::renderHome(const OledState &st) {
    renderHeader(st);
    const OledModelSummary &m = st.models[st.active_model & 7];

    // Row 1 (y=11..19): ST & TH center-notched horizontal EdgeTX stick sliders
    drawMiniText(1, 12, "ST", true);
    drawBarCenter(10, 11, 52, 8, st.src_st);
    drawMiniText(66, 12, "TH", true);
    drawBarCenter(75, 11, 52, 8, st.src_th);

    if (_h == 32) {
        // Compact bottom telemetry strip (y=22..31)
        hline(0, 21, WIDTH, true);
        char modbuf[10];
        snprintf(modbuf, sizeof(modbuf), "%s", modShort(m));
        drawText(1, 24, modbuf, true);

        // ARM BLK! or Throttle 50/50 vs 70/30 vs LOCK badge
        if (st.arm_blocked) {
            const bool blink = ((st.now_ms / 300) & 1) != 0;
            if (blink) fillRect(29, 23, 51, 9, true);
            drawText(31, 24, "ARM BLK!", !blink);
        } else {
            const char *tstr = !st.thr_safe ? "LOCK!" : (st.thr_mode == 2 ? "70/30" : (st.thr_mode == 1 ? "50/50" : "UNK"));
            if (!st.thr_safe) {
                fillRect(30, 23, 33, 9, true);
                drawText(32, 24, tstr, false);
            } else {
                drawText(32, 24, tstr, true);
            }
        }

        // Right telemetry badge
        char rbuf[16];
        if (m.module_type == 2 && st.crsf_active) {
            if (st.crsf_sup) snprintf(rbuf, sizeof(rbuf), "FS:NP");
            else if (st.crsf_link) snprintf(rbuf, sizeof(rbuf), "LQ%3u%%", st.crsf_lq);
            else snprintf(rbuf, sizeof(rbuf), "NO RX");
        } else if (m.module_type == 1) {
            if (st.cyrf_binding) {
                const bool blink = ((st.now_ms / 300) & 1) != 0;
                if (blink) fillRect(88, 23, 39, 9, true);
                drawText(91, 24, "BIND!", !blink);
                return;
            }
            snprintf(rbuf, sizeof(rbuf), st.cyrf_ok ? "RF OK" : "RF --");
        } else {
            snprintf(rbuf, sizeof(rbuf), st.fresh ? "HB:%s" : "NO STM", st.stm_hb ? "OK" : "!");
        }
        drawTextRight(127, 24, rbuf, true);
        return;
    }

    // 128x64 extra space: TR & FN sliders + CH1..CH4 bars + telemetry footer
    drawMiniText(1, 23, "TR", true);
    drawBarCenter(10, 22, 52, 7, st.src_tr);
    drawMiniText(66, 23, "FN", true);
    drawBarCenter(75, 22, 52, 7, st.src_fn);

    hline(0, 32, WIDTH, true);
    for (int c = 0; c < 4; ++c) {
        int col = (c & 1) * 64;
        int row = 35 + (c >> 1) * 9;
        char lbl[4];
        snprintf(lbl, sizeof(lbl), "C%d", c + 1);
        drawMiniText(col + 1, row + 1, lbl, true);
        int16_t norm = static_cast<int16_t>((st.ch_us[c] - 1500) * 2);
        drawBarCenter(col + 10, row, 52, 7, norm);
    }

    hline(0, 54, WIDTH, true);
    drawText(1, 56, modShort(m), true);
    if (st.arm_blocked) {
        const bool blink = ((st.now_ms / 300) & 1) != 0;
        if (blink) fillRect(30, 55, 51, 9, true);
        drawText(32, 56, "ARM BLK!", !blink);
    } else {
        const char *tstr = !st.thr_safe ? "LOCK!" : (st.thr_mode == 2 ? "70/30" : (st.thr_mode == 1 ? "50/50" : "UNK"));
        if (!st.thr_safe) {
            fillRect(32, 55, 34, 9, true);
            drawText(34, 56, tstr, false);
        } else {
            drawText(34, 56, tstr, true);
        }
    }
    char rbuf[16];
    if (m.module_type == 2 && st.crsf_active) {
        if (st.crsf_link) snprintf(rbuf, sizeof(rbuf), "LQ%u%% -%u", st.crsf_lq, st.crsf_rssi);
        else snprintf(rbuf, sizeof(rbuf), "%uHz NO RX", st.crsf_rate_hz);
    } else if (m.module_type == 1) {
        snprintf(rbuf, sizeof(rbuf), st.cyrf_binding ? "BINDING" : (st.cyrf_ok ? "CYRF OK" : "CYRF ERR"));
    } else {
        snprintf(rbuf, sizeof(rbuf), "%uHz %s", st.telem_hz, st.stm_hb ? "OK" : "!");
    }
    drawTextRight(127, 56, rbuf, true);
}

/* ── Screen 1: STICKS & BUTTONS (EdgeTX Inputs View) ────────────────────── */
void OledUi::renderSticks(const OledState &st) {
    renderHeader(st, "STICKS");

    const char *labels[4] = { "ST", "TH", "TR", "FN" };
    const int16_t vals[4] = { st.src_st, st.src_th, st.src_tr, st.src_fn };
    for (int i = 0; i < 4; ++i) {
        int col = (i & 1) * 64;
        int row = 11 + (i >> 1) * 9;
        drawMiniText(col + 1, row + 1, labels[i], true);
        drawBarCenter(col + 10, row, 34, 7, vals[i]);
        char vb[6];
        snprintf(vb, sizeof(vb), "%d", vals[i] / 10);
        drawMiniText(col + 46, row + 1, vb, true);
    }

    if (_h == 32) {
        // Button state pills across bottom strip (y=28? tight! use mini boxes y=26..31)
        const char *bnames[3] = { "SW", "MN", "ST" };
        const uint8_t bvals[3] = { st.btn_rocker, st.btn_menu, st.btn_set };
        for (int i = 0; i < 3; ++i) {
            int bx = 8 + i * 40;
            if (bvals[i]) {
                fillRect(bx, 28, 30, 4, true);
            } else {
                hline(bx, 31, 30, true);
            }
            (void)bnames;
        }
        return;
    }

    // 128x64: full CH1..CH4 µs readouts + labeled button boxes
    hline(0, 30, WIDTH, true);
    for (int c = 0; c < 4; ++c) {
        int col = (c & 1) * 64;
        int row = 33 + (c >> 1) * 9;
        char cb[12];
        snprintf(cb, sizeof(cb), "CH%d %4d", c + 1, st.ch_us[c]);
        drawText(col + 2, row, cb, true);
    }
    const char *bn[3] = { "SW", "MENU", "SET" };
    const uint8_t bv[3] = { st.btn_rocker, st.btn_menu, st.btn_set };
    for (int i = 0; i < 3; ++i) {
        int bx = 4 + i * 42;
        if (bv[i]) {
            fillRect(bx, 53, 36, 9, true);
            drawText(bx + (36 - static_cast<int>(strlen(bn[i])) * 6) / 2, 54, bn[i], false);
        } else {
            rect(bx, 53, 36, 9, true);
            drawText(bx + (36 - static_cast<int>(strlen(bn[i])) * 6) / 2, 54, bn[i], true);
        }
    }
}

/* ── Screen 2: TELEMETRY (ELRS CRSF / Traxxas CYRF) ─────────────────────── */
void OledUi::renderTelem(const OledState &st) {
    const OledModelSummary &m = st.models[st.active_model & 7];
    if (m.module_type == 2) {
        const bool is64 = (_h == 64);
        char b[28];
        if (_telem_page == OLED_TP_LINK) {
            renderHeader(st, "LINK 1/5");
            char lq[12];
            if (st.crsf_link) snprintf(lq, sizeof(lq), "%u%%", st.crsf_lq);
            else snprintf(lq, sizeof(lq), "--");
            drawBigText(2, 12, lq, true);

            snprintf(b, sizeof(b), st.crsf_link ? "-%udBm" : "NO LINK", st.crsf_rssi);
            drawTextRight(126, 11, b, true);
            if (st.crsf_link) {
                snprintf(b, sizeof(b), "S%+d %umW", st.crsf_snr, st.crsf_pwr_mw);
            } else {
                snprintf(b, sizeof(b), "%luk %uHz",
                         static_cast<unsigned long>(st.crsf_baud / 1000), st.crsf_rate_hz);
            }
            drawTextRight(126, 22, b, true);

            if (is64) {
                drawBarLeft(2, 30, 124, 8, st.crsf_link ? st.crsf_lq : 0);
                snprintf(b, sizeof(b), "%luk %uHz %s",
                         static_cast<unsigned long>(st.crsf_baud / 1000), st.crsf_rate_hz,
                         st.crsf_locked ? "LOCK" : "FREE");
                drawText(2, 42, b, true);
                snprintf(b, sizeof(b), "TX:%lu DL:%u%% %s",
                         static_cast<unsigned long>(st.crsf_tx), st.crsf_dl_lq,
                         st.crsf_sup ? "FS" : "OK");
                drawText(2, 53, b, true);
            }
        } else if (_telem_page == OLED_TP_HUD) {
            renderHeader(st, "HUD 2/5");
            // Artificial horizon box (left side)
            const int bx = 1, by = 10, bw = is64 ? 64 : 52, bh = is64 ? 52 : 21;
            const int cx = bx + bw / 2;
            const int cy = by + bh / 2;
            rect(bx, by, bw, bh, true);

            if (st.att_valid) {
                const float roll_rad  = (static_cast<float>(st.att_roll_ddeg) * 0.1f) * 0.01745329f;
                const float pitch_deg = static_cast<float>(st.att_pitch_ddeg) * 0.1f;
                const float ppd       = is64 ? 0.55f : 0.30f; // pixels per degree pitch
                const float dy        = pitch_deg * ppd;
                const float span      = static_cast<float>(bw / 2 - 2);
                const float cosr      = cosf(roll_rad);
                const float sinr      = sinf(roll_rad);
                int hx0 = static_cast<int>(cx - cosr * span);
                int hy0 = static_cast<int>(cy + dy + sinr * span);
                int hx1 = static_cast<int>(cx + cosr * span);
                int hy1 = static_cast<int>(cy + dy - sinr * span);
                // Clip strictly inside the HUD frame
                const int lx = bx + 1, rx = bx + bw - 2, ty = by + 1, bot = by + bh - 2;
                int steps = (bw > bh ? bw : bh) * 2;
                for (int i = 0; i <= steps; ++i) {
                    int px = hx0 + ((hx1 - hx0) * i) / steps;
                    int py = hy0 + ((hy1 - hy0) * i) / steps;
                    if (px >= lx && px <= rx && py >= ty && py <= bot) {
                        setPixel(px, py, true);
                    }
                }
            } else {
                // Dotted flat horizon when no attitude frame received yet
                for (int x = bx + 4; x < bx + bw - 4; x += 4) setPixel(x, cy, true);
            }
            // Center aircraft reticle (-o-)
            hline(cx - 7, cy, 5, true);
            hline(cx + 3, cy, 5, true);
            setPixel(cx, cy, true);
            setPixel(cx, cy + 1, true);

            // Digital attitude + flight mode on the right
            const int rx = bx + bw + 4;
            if (st.att_valid) {
                snprintf(b, sizeof(b), "R%+d P%+d", st.att_roll_ddeg / 10, st.att_pitch_ddeg / 10);
                drawText(rx, 11, b, true, 12);
            } else {
                drawText(rx, 11, "NO ATT", true);
            }
            if (st.fm_valid && st.flight_mode[0]) {
                drawText(rx, 21, st.flight_mode, true, 11);
            } else {
                drawText(rx, 21, "NO MODE", true);
            }
            if (is64) {
                if (st.gps_valid) {
                    snprintf(b, sizeof(b), "H:%u*", st.gps_hdg_cdeg / 100);
                    drawText(rx, 33, b, true);
                    snprintf(b, sizeof(b), "A:%dm", st.gps_alt_m);
                    drawText(rx, 43, b, true);
                    snprintf(b, sizeof(b), "V:%uk", st.gps_spd_dkmh / 10);
                    drawText(rx, 53, b, true);
                } else {
                    drawText(rx, 33, "NO GPS", true);
                }
            }
        } else if (_telem_page == OLED_TP_BATT) {
            renderHeader(st, "BATT 3/5");
            if (st.vbatt_valid) {
                char vb[10];
                snprintf(vb, sizeof(vb), "%u.%uV", st.vbatt_dv / 10, st.vbatt_dv % 10);
                drawBigText(2, 12, vb, true);
                snprintf(b, sizeof(b), "%u.%uA", st.vbatt_da / 10, st.vbatt_da % 10);
                drawTextRight(126, 11, b, true);
                snprintf(b, sizeof(b), "%lumAh %u%%",
                         static_cast<unsigned long>(st.vbatt_mah), st.vbatt_pct);
                drawTextRight(126, 22, b, true);
                if (is64) {
                    drawBarLeft(2, 34, 124, 10, st.vbatt_pct);
                    snprintf(b, sizeof(b), "REMAIN: %u%%", st.vbatt_pct);
                    drawText(2, 49, b, true);
                }
            } else {
                drawText(16, is64 ? 28 : 16, "NO VEHICLE BATT", true);
            }
        } else if (_telem_page == OLED_TP_GPS) {
            renderHeader(st, "GPS 4/5");
            if (st.gps_valid) {
                const char lat_c = (st.gps_lat_e7 < 0) ? 'S' : 'N';
                const char lon_c = (st.gps_lon_e7 < 0) ? 'W' : 'E';
                const uint32_t ala = static_cast<uint32_t>(st.gps_lat_e7 < 0 ? -st.gps_lat_e7 : st.gps_lat_e7);
                const uint32_t alo = static_cast<uint32_t>(st.gps_lon_e7 < 0 ? -st.gps_lon_e7 : st.gps_lon_e7);
                snprintf(b, sizeof(b), "%lu.%05lu%c",
                         static_cast<unsigned long>(ala / 10000000UL),
                         static_cast<unsigned long>((ala % 10000000UL) / 100UL), lat_c);
                drawText(2, 11, b, true);
                snprintf(b, sizeof(b), "%lu.%05lu%c",
                         static_cast<unsigned long>(alo / 10000000UL),
                         static_cast<unsigned long>((alo % 10000000UL) / 100UL), lon_c);
                drawText(2, 22, b, true);

                snprintf(b, sizeof(b), "%uS", st.gps_sats);
                drawTextRight(126, 11, b, true);
                snprintf(b, sizeof(b), "%ukmh", st.gps_spd_dkmh / 10);
                drawTextRight(126, 22, b, true);

                if (is64) {
                    hline(0, 33, WIDTH, true);
                    snprintf(b, sizeof(b), "ALT: %dm", st.gps_alt_m);
                    drawText(2, 38, b, true);
                    snprintf(b, sizeof(b), "HDG: %u deg", st.gps_hdg_cdeg / 100);
                    drawText(2, 49, b, true);
                }
            } else {
                drawText(24, is64 ? 28 : 16, "NO GPS FIX", true);
            }
        } else {
            // OLED_TP_FLIGHT
            renderHeader(st, "MODE 5/5");
            const char *fm = (st.fm_valid && st.flight_mode[0]) ? st.flight_mode : "---";
            drawBigText(2, 12, fm, true);
            if (!is64) {
                if (st.vario_valid) {
                    snprintf(b, sizeof(b), "%+.1f", st.vario_cms / 100.0f);
                    drawTextRight(126, 11, b, true);
                }
                if (st.baro_alt_valid) {
                    snprintf(b, sizeof(b), "%dm", st.baro_alt_dm / 10);
                } else if (st.gps_valid) {
                    snprintf(b, sizeof(b), "%dm", st.gps_alt_m);
                } else {
                    snprintf(b, sizeof(b), "DL%u%%", st.crsf_dl_lq);
                }
                drawTextRight(126, 22, b, true);
            } else {
                hline(0, 31, WIDTH, true);
                if (st.vario_valid) {
                    snprintf(b, sizeof(b), "VARIO: %+.1f m/s", st.vario_cms / 100.0f);
                } else {
                    snprintf(b, sizeof(b), "VARIO: --");
                }
                drawText(2, 35, b, true);
                if (st.baro_alt_valid) {
                    snprintf(b, sizeof(b), "BARO ALT: %d.%dm", st.baro_alt_dm / 10, abs(st.baro_alt_dm % 10));
                } else if (st.gps_valid) {
                    snprintf(b, sizeof(b), "GPS ALT: %dm", st.gps_alt_m);
                } else {
                    snprintf(b, sizeof(b), "ALT: --");
                }
                drawText(2, 45, b, true);
                snprintf(b, sizeof(b), "DL LQ:%u%%  SATS:%u", st.crsf_dl_lq, st.gps_sats);
                drawText(2, 55, b, true);
            }
        }
        return;
    }

    if (m.module_type == 1) {
        renderHeader(st, "TRAXXAS RF");
        if (st.cyrf_binding) {
            const bool blink = ((st.now_ms / 300) & 1) != 0;
            if (blink) fillRect(0, 10, WIDTH, 11, true);
            drawText(14, 12, "BINDING RX...", !blink);
            drawTextRight(126, 23, "SET*:CANCEL", true);
        } else {
            drawBigText(2, 12, modShort(m), true);
            drawTextRight(126, 12, st.cyrf_ok ? "CYRF OK" : "NO CYRF", true);
            drawTextRight(126, 22, "SET*:BIND", true);
        }
        if (_h == 64) {
            hline(0, 34, WIDTH, true);
            drawText(2, 38, st.cyrf_binding ? "WAITING FOR RX..." : "HOLD SET: BIND RX", true);
            drawText(2, 48, st.stm_hb ? "STM8 HB: OK" : "STM8 HB: LOST!", true);
        }
        return;
    }

    renderHeader(st, "RADIO INFO");
    char b[22];
    snprintf(b, sizeof(b), "STM8: %uHz %s", st.telem_hz, st.fresh ? "OK" : "ERR");
    drawText(2, 12, b, true);
    snprintf(b, sizeof(b), "WIFI: %s",
             st.wifi_sta == 1 ? "HOME STA" : (st.wifi_sta == 2 ? "CONNECT" : (st.wifi_sta == 3 ? "AP FB" : "AP MODE")));
    drawText(2, 22, b, true);
    if (_h == 64) {
        snprintf(b, sizeof(b), "HB: %s  RF: OFF", st.stm_hb ? "OK" : "WAIT");
        drawText(2, 34, b, true);
        snprintf(b, sizeof(b), "BAT: %u.%02uV (%u%%)",
                 st.bat_mv / 1000, (st.bat_mv % 1000) / 10, st.bat_pct);
        drawText(2, 46, b, true);
    }
}

/* ── Screen 3: MODELS (EdgeTX Scrollable Model Select) ──────────────────── */
void OledUi::renderModels(const OledState &st) {
    renderHeader(st, "MODELS");
    const int vis = (_h == 64) ? 6 : 2; // 2 tall crisp rows on 128x32 (plus header)
    if (_cursor < _scroll) _scroll = _cursor;
    if (_cursor >= _scroll + vis) _scroll = static_cast<uint8_t>(_cursor - vis + 1);

    const int row_h = (_h == 64) ? 9 : 11;
    const int y0    = (_h == 64) ? 10 : 10;

    for (int r = 0; r < vis; ++r) {
        const int idx = _scroll + r;
        if (idx >= 8) break;
        const OledModelSummary &m = st.models[idx];
        const int y = y0 + r * row_h;
        const bool sel = (idx == _cursor);
        const bool act = (idx == st.active_model);

        if (sel) fillRect(0, y, WIDTH, row_h, true);
        char line[22];
        char nm[11];
        if (m.used && m.name[0]) {
            strncpy(nm, m.name, 10);
            nm[10] = '\0';
        } else {
            snprintf(nm, sizeof(nm), "(Empty)");
        }
        snprintf(line, sizeof(line), "%c%d %s", act ? '*' : ' ', idx + 1, nm);
        drawText(2, y + (row_h - 7) / 2, line, !sel, 14);
        drawTextRight(126, y + (row_h - 7) / 2, modShort(m), !sel);
    }
}

/* ── Screen 4: SYS (IP / Wi-Fi / STM8 / Quick IMU Neutral) ──────────────── */
void OledUi::renderSys(const OledState &st) {
    renderHeader(st, "SYS");
    const bool zero_flash = (_imu_zero_until_ms != 0) &&
                            (static_cast<int32_t>(st.now_ms - _imu_zero_until_ms) < 0);
    const char *wtag = (st.wifi_sta == 1) ? "STA"
                     : (st.wifi_sta == 2) ? "..."
                     : (st.wifi_sta == 3) ? "FB" : "AP";
    const char *ip_str = st.wifi_ip[0] ? st.wifi_ip : "10.0.0.1";
    char b[28];

    if (_h == 32) {
        if (zero_flash) {
            fillRect(0, 10, WIDTH, 21, true);
            drawText(28, 17, "IMU ZEROED!", false);
            return;
        }
        drawText(2, 11, ip_str, true, 16);
        drawTextRight(126, 11, wtag, true);
        if (st.fresh) {
            snprintf(b, sizeof(b), "STM %u.%uk", st.telem_hz / 1000, (st.telem_hz % 1000) / 100);
        } else {
            snprintf(b, sizeof(b), "STM --");
        }
        drawText(2, 22, b, true);
        drawTextRight(126, 22, "SET*:IMU0", true);
        return;
    }

    // 128x64 layout
    snprintf(b, sizeof(b), "IP: %s", ip_str);
    drawText(2, 11, b, true);
    if (st.wifi_sta == 1) {
        snprintf(b, sizeof(b), "WIFI: STA %ddBm", st.wifi_rssi);
    } else {
        snprintf(b, sizeof(b), "WIFI: %s",
                 st.wifi_sta == 2 ? "CONNECTING" : (st.wifi_sta == 3 ? "AP FALLBACK" : "AP MODE"));
    }
    drawText(2, 22, b, true);
    if (st.bat_usb) {
        snprintf(b, sizeof(b), "BAT: USB ONLY");
    } else {
        snprintf(b, sizeof(b), "BAT: %u.%02uV (%u%%)",
                 st.bat_mv / 1000, (st.bat_mv % 1000) / 10, st.bat_pct);
    }
    drawText(2, 33, b, true);
    snprintf(b, sizeof(b), "STM8: %uHz %s", st.telem_hz, st.fresh ? "OK" : "ERR");
    drawText(2, 44, b, true);
    if (zero_flash) {
        fillRect(0, 54, WIDTH, 10, true);
        drawText(10, 55, "IMU NEUTRAL SAVED!", false);
    } else {
        hline(0, 53, WIDTH, true);
        drawText(10, 55, "SET*: CAPTURE IMU0", true);
    }
}

/* ── Overlay: Full-Screen Flashing LOW BATTERY Warning ──────────────────── */
void OledUi::renderLowBat(const OledState &st) {
    const bool blink = ((st.now_ms / 350) & 1) != 0;
    const bool inv = st.bat_crit && blink;
    if (inv) fillRect(0, 0, WIDTH, _h, true);

    // Flashing border
    if (blink || st.bat_crit) {
        rect(0, 0, WIDTH, _h, !inv);
        rect(1, 1, WIDTH - 2, _h - 2, !inv);
    }

    char vbuf[10];
    snprintf(vbuf, sizeof(vbuf), "%u.%02uV", st.bat_mv / 1000, (st.bat_mv % 1000) / 10);

    if (_h == 32) {
        // High-impact half-height alert: big icon + title + voltage
        rect(5, 8, 18, 16, !inv);
        fillRect(23, 12, 3, 8, !inv);
        if (blink) fillRect(9, 12, 10, 8, !inv);

        drawText(30, 5, st.bat_crit ? "CRITICAL BAT!" : "LOW BATTERY!", !inv);
        drawBigText(30, 14, vbuf, !inv);
        return;
    }

    // Full 128x64 alert
    rect(46, 5, 34, 14, !inv);
    fillRect(80, 9, 4, 6, !inv);
    if (blink) fillRect(50, 9, 26, 6, !inv);

    const char *title = st.bat_crit ? "CRITICAL BATTERY" : "LOW BATTERY";
    drawText((WIDTH - static_cast<int>(strlen(title)) * 6) / 2, 23, title, !inv);
    drawBigText((WIDTH - static_cast<int>(strlen(vbuf)) * 12) / 2, 34, vbuf, !inv);

    char cell[22];
    const uint16_t cv = st.bat_mv / 2;
    snprintf(cell, sizeof(cell), "%u.%02uV/c  KEY=SNOOZE", cv / 1000, (cv % 1000) / 10);
    drawText((WIDTH - static_cast<int>(strlen(cell)) * 6) / 2, 52, cell, !inv);
}

#ifdef OLED_UI_HOST_SIM
/* ── C ABI exports for Python/HTML5 PC Simulator (ctypes) ───────────────── */
static OledUi g_sim_ui;

extern "C" {
void sim_reset() {
    g_sim_ui.reset();
}
void sim_set_screen(uint8_t scr) {
    g_sim_ui.setScreen(scr);
}
void sim_set_telem_page(uint8_t tp) {
    g_sim_ui.setTelemPage(tp);
}
int sim_update(const OledState *st, uint8_t *out_fb, int *out_screen, int *out_cursor,
               int *out_alert, int *out_bind_toggle, int *out_tp, int *out_imu_zero) {
    int8_t sel = -1;
    bool bind_tog = false;
    bool imu_zero = false;
    g_sim_ui.update(*st, &sel, &bind_tog, &imu_zero);
    if (out_fb) memcpy(out_fb, g_sim_ui.framebuffer(), OledUi::FB_SIZE);
    if (out_screen) *out_screen = g_sim_ui.screen();
    if (out_cursor) *out_cursor = g_sim_ui.cursor();
    if (out_alert)  *out_alert  = g_sim_ui.alertShowing() ? 1 : 0;
    if (out_bind_toggle) *out_bind_toggle = bind_tog ? 1 : 0;
    if (out_tp) *out_tp = g_sim_ui.telemPage();
    if (out_imu_zero) *out_imu_zero = imu_zero ? 1 : 0;
    return static_cast<int>(sel);
}
}
#endif
