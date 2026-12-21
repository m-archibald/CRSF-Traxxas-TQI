/*
 * Traxxas TQi (XVE-SA10044 / STM8S207S8T6C) Controller Scanner Firmware (v2.0)
 *
 * - Packed 12-byte fast telemetry @ 1,000,000 baud (8N1) -> ~8,333 Hz constant
 *   Option B 10-bit packing: [seq, st_L, th_L, tr_L, fn_L, msbs, btns] + CRC-8
 * - 8 interleaved ADC2 reads per frame (2/pot @ 2.67 MHz) + 2-frame boxcar = 4x avg
 * - Separate MSG_STATUS (0x02) on change + 10 Hz heartbeat
 * - Autonomous LED software PWM (~166 Hz, 2% steps) + on_ms/off_ms blink patterns
 * - ESP32 1 Hz heartbeat watchdog (2,500 ms timeout):
 *     link_ok=0 -> Red fault blink (100/400 ms @ 80%), Green OFF, CYRF6936 OFF
 *     link_ok=1 -> restores commanded LED & CYRF states
 * - Magic-guarded CMD_ENTER_BOOT -> ensures OPTBL (0x487E/7F) & WWDG resets into
 *   ST factory UART3 ROM bootloader (UM0560)
 */

#include "stm8s207.h"
#include "traxxas_rf.h"

/* ── Build-time config ──────────────────────────────────────────────────── */
#define FW_VERSION_MAJOR   2
#define FW_VERSION_MINOR   5

#define DEBOUNCE_MS        20     /* button / switch debounce (ms) */
#define SET_BIND_HOLD_MS   1000   /* hold SET 1 s in Traxxas mode to start bind */
#define STATUS_PERIOD_MS   100    /* 10 Hz MSG_STATUS */
#define HB_TIMEOUT_MS      2500   /* 2.5 s watchdog for 1 Hz ESP32 HB */
#define PWM_STEPS          50     /* 50 steps -> ~166 Hz PWM, 2% resolution */

/* Fault / waiting-for-ESP32 indicator pattern */
#define FAULT_RED_DUTY     80
#define FAULT_RED_ON_MS    100
#define FAULT_RED_OFF_MS   400

/* UART3 baud @ 16 MHz HSI (write BRR2 BEFORE BRR1!) */
#if defined(UART_BAUD_921600)
#define UART3_BRR2_VAL     0x01
#define UART3_BRR1_VAL     0x01
#elif defined(UART_BAUD_115200)
#define UART3_BRR2_VAL     0x0B
#define UART3_BRR1_VAL     0x08
#else
#define UART3_BRR2_VAL     0x00   /* 1,000,000 exact (0.00% divider error) */
#define UART3_BRR1_VAL     0x01
#endif

/* ADC2 prescaler: SPSEL=011 (/6) -> 2.67 MHz @ 16 MHz (5.25 us/sample) */
#define ADC2_CR1_START     (0x30 | ADC2_CR1_ADON)

/* ── Protocol constants ─────────────────────────────────────────────────── */
#define SYNC1              0xAA
#define SYNC2              0x55

#define MSG_TELEMETRY      0x01
#define MSG_STATUS         0x02
#define CMD_SET_LED        0x10
#define CMD_SET_CYRF       0x11
#define CMD_GET_INFO       0x12
#define CMD_GET_STATUS     0x13
#define CMD_HEARTBEAT      0x14
#define CMD_SET_MODE       0x15  /* [rf_mode, rx_num, telem_div] */
#define CMD_SET_MIX        0x16  /* [idx, ch, src, weight, offset, expo, op, gate] */
#define CMD_CLEAR_MIXES    0x17  /* [] */
#define CMD_SET_EXT_IN     0x18  /* [6 x int16 LE: mpu_x..gz] */
#define CMD_BIND           0x19  /* [enable: 0=cancel, 1=start] */
#define CMD_SET_CAL        0x1A  /* [14 x uint16 LE endpoints + 4 x uint8 deadband] */
#define CMD_ENTER_BOOT     0x1F
#define MSG_ACK            0x80
#define MSG_INFO           0x81

#define MAX_MIXES          16

#define ACK_OK             0x00
#define ACK_BAD_ARG        0x01
#define ACK_UNKNOWN        0x02

#define BOOT_MAGIC_0       0xB0
#define BOOT_MAGIC_1       0x07
#define BOOT_MAGIC_2       0x5A
#define BOOT_MAGIC_3       0xA5

#define MAX_RX_PAYLOAD     40
#define RX_RING_SIZE       64
#define RX_RING_MASK       (RX_RING_SIZE - 1)
#define TELEM_PAYLOAD_LEN  7
#define TELEM_FRAME_LEN    (4 + TELEM_PAYLOAD_LEN + 1) /* 12 bytes */

/* ── Fast CRC-8/SMBUS (poly 0x07, init 0x00) lookup table in Flash ──────── */
static const uint8_t crc8_lut[256] = {
    0x00,0x07,0x0E,0x09,0x1C,0x1B,0x12,0x15,0x38,0x3F,0x36,0x31,0x24,0x23,0x2A,0x2D,
    0x70,0x77,0x7E,0x79,0x6C,0x6B,0x62,0x65,0x48,0x4F,0x46,0x41,0x54,0x53,0x5A,0x5D,
    0xE0,0xE7,0xEE,0xE9,0xFC,0xFB,0xF2,0xF5,0xD8,0xDF,0xD6,0xD1,0xC4,0xC3,0xCA,0xCD,
    0x90,0x97,0x9E,0x99,0x8C,0x8B,0x82,0x85,0xA8,0xAF,0xA6,0xA1,0xB4,0xB3,0xBA,0xBD,
    0xC7,0xC0,0xC9,0xCE,0xDB,0xDC,0xD5,0xD2,0xFF,0xF8,0xF1,0xF6,0xE3,0xE4,0xED,0xEA,
    0xB7,0xB0,0xB9,0xBE,0xAB,0xAC,0xA5,0xA2,0x8F,0x88,0x81,0x86,0x93,0x94,0x9D,0x9A,
    0x27,0x20,0x29,0x2E,0x3B,0x3C,0x35,0x32,0x1F,0x18,0x11,0x16,0x03,0x04,0x0D,0x0A,
    0x57,0x50,0x59,0x5E,0x4B,0x4C,0x45,0x42,0x6F,0x68,0x61,0x66,0x73,0x74,0x7D,0x7A,
    0x89,0x8E,0x87,0x80,0x95,0x92,0x9B,0x9C,0xB1,0xB6,0xBF,0xB8,0xAD,0xAA,0xA3,0xA4,
    0xF9,0xFE,0xF7,0xF0,0xE5,0xE2,0xEB,0xEC,0xC1,0xC6,0xCF,0xC8,0xDD,0xDA,0xD3,0xD4,
    0x69,0x6E,0x67,0x60,0x75,0x72,0x7B,0x7C,0x51,0x56,0x5F,0x58,0x4D,0x4A,0x43,0x44,
    0x19,0x1E,0x17,0x10,0x05,0x02,0x0B,0x0C,0x21,0x26,0x2F,0x28,0x3D,0x3A,0x33,0x34,
    0x4E,0x49,0x40,0x47,0x52,0x55,0x5C,0x5B,0x76,0x71,0x78,0x7F,0x6A,0x6D,0x64,0x63,
    0x3E,0x39,0x30,0x37,0x22,0x25,0x2C,0x2B,0x06,0x01,0x08,0x0F,0x1A,0x1D,0x14,0x13,
    0xAE,0xA9,0xA0,0xA7,0xB2,0xB5,0xBC,0xBB,0x96,0x91,0x98,0x9F,0x8A,0x8D,0x84,0x83,
    0xDE,0xD9,0xD0,0xD7,0xC2,0xC5,0xCC,0xCB,0xE6,0xE1,0xE8,0xEF,0xFA,0xFD,0xF4,0xF3
};

#define crc8_step(crc, b) crc8_lut[(uint8_t)((crc) ^ (b))]

/* 0=steering (AIN0), 1=throttle (AIN2), 2=trim (AIN1), 3=knob (AIN3) */
static const uint8_t adc_ch_lut[4] = {0, 2, 1, 3};

/* ── LED state ──────────────────────────────────────────────────────────── */
typedef struct {
    uint8_t  duty_pct;    /* 0..100 */
    uint16_t on_ms;       /* 0 = solid at duty_pct */
    uint16_t off_ms;      /* blink OFF time (ms) */
    uint8_t  phase_on;    /* current blink phase */
    uint16_t timer_ms;    /* ms elapsed in current blink phase */
} led_cfg_t;

static led_cfg_t g_led[2] = {
    { 100, 0, 0, 1, 0 },  /* 0 = Green: default ON when ESP32 connects */
    {   0, 0, 0, 0, 0 }   /* 1 = Red:   default OFF when ESP32 connects */
};
static uint8_t  g_fault_phase_on = 1;
static uint16_t g_fault_timer_ms = 0;
static uint8_t  g_pwm_cnt = 0;
static uint8_t  g_green_out = 0;
static uint8_t  g_red_out = 0;

/* ── System state ───────────────────────────────────────────────────────── */
static uint8_t  g_seq = 0;
static uint8_t  g_cyrf_enabled = 0;
static uint8_t  g_rf_mode = RF_MODE_SCAN_ONLY;
static uint8_t  g_rf_rx_num = 0;
static uint8_t  g_telem_div = 1;       /* 1 = ~8.3 kHz, 80 = ~100 Hz (RF priority) */
static uint8_t  g_telem_cnt = 0;
static uint8_t  g_link_ok = 0;        /* starts 0 until first HB/cmd */
static uint16_t g_hb_age_ms = HB_TIMEOUT_MS;
static uint8_t  g_status_div_ms = 0;
static uint8_t  g_status_dirty = 1;
static uint8_t  g_rst_sr_boot = 0;

/* On-STM8 mix table + external MPU-6050 input hooks (used when CYRF6936 port runs) */
typedef struct {
    uint8_t ch;
    uint8_t src;
    int8_t  weight;
    int8_t  offset;
    int8_t  expo;
    uint8_t op;
    uint8_t gate;
} mix_line_t;

static mix_line_t g_mixes[MAX_MIXES];
static uint8_t    g_mix_count = 0;
static int16_t    g_ext_mpu[6] = {0, 0, 0, 0, 0, 0};

/* Synced calibration endpoints from ESP32-C3 (seeded from README.md measurements) */
typedef struct {
    uint16_t st_min, st_mid, st_max;
    uint16_t th_fwd, th_mid50, th_mid70, th_rev, th_window;
    uint16_t tr_min, tr_mid, tr_max;
    uint16_t fn_min, fn_mid, fn_max;
    uint8_t  st_db, th_db, tr_db, fn_db;
} cal_cfg_t;

static cal_cfg_t g_cal = {
    40, 469, 1006,
    39, 549, 751, 950, 55,
    40, 512, 1023,
    40, 558, 1023,
    8, 8, 6, 6
};

#define THR_MODE_UNKNOWN   0
#define THR_MODE_50_50     1
#define THR_MODE_70_30     2

static uint8_t  g_thr_mode = THR_MODE_UNKNOWN;
static uint16_t g_set_hold_ms = 0;
static uint8_t  g_set_bind_fired = 0;
static uint8_t  g_set_prev_state = 0;

static uint8_t  g_tx_buf[TELEM_FRAME_LEN];
static uint16_t g_adc_cur[4];
static uint16_t g_adc_prev[4];

typedef struct {
    uint8_t state;
    uint8_t count;
} debounce_t;

static debounce_t g_db_rocker = {0, 0};
static debounce_t g_db_menu   = {0, 0};
static debounce_t g_db_set    = {0, 0};

typedef enum {
    RX_SYNC1 = 0,
    RX_SYNC2,
    RX_MSG_ID,
    RX_LEN,
    RX_PAYLOAD,
    RX_CRC
} rx_state_t;

static volatile uint8_t g_rx_ring[RX_RING_SIZE];
static volatile uint8_t g_rx_head = 0;
static uint8_t          g_rx_tail = 0;
static volatile uint8_t g_rx_err_flag = 0;

static rx_state_t g_rx_state = RX_SYNC1;
static uint8_t    g_rx_id = 0;
static uint8_t    g_rx_len = 0;
static uint8_t    g_rx_idx = 0;
static uint8_t    g_rx_crc = 0;
static uint8_t    g_rx_buf[MAX_RX_PAYLOAD];

static uint8_t    g_cmd_pending = 0;
static uint8_t    g_cmd_id = 0;
static uint8_t    g_cmd_len = 0;
static uint8_t    g_cmd_buf[MAX_RX_PAYLOAD];

/* ── Hardware helpers ───────────────────────────────────────────────────── */
static void drive_cyrf_pin(uint8_t enabled) {
    /* PD2 = CYRF6936 RST (active-HIGH: 1=reset/OFF, 0=running/ON) */
    if (enabled) {
        PD_ODR &= (uint8_t)~0x04;
    } else {
        PD_ODR |= 0x04;
    }
}

static void drive_green_led(uint8_t on) {
    /* PD7 active-LOW open-drain */
    if (on) {
        PD_ODR &= (uint8_t)~0x80;
        PD_DDR |= 0x80;
    } else {
        PD_ODR |= 0x80;
        PD_DDR &= (uint8_t)~0x80;
    }
}

static void drive_red_led(uint8_t on) {
    /* PG1 active-LOW open-drain */
    if (on) {
        PG_ODR &= (uint8_t)~0x02;
        PG_DDR |= 0x02;
    } else {
        PG_ODR |= 0x02;
        PG_DDR &= (uint8_t)~0x02;
    }
}

static void led_tick_1ms(led_cfg_t *l) {
    if (l->on_ms == 0 || l->duty_pct == 0) {
        l->phase_on = (l->duty_pct > 0) ? 1 : 0;
        l->timer_ms = 0;
        return;
    }
    l->timer_ms++;
    if (l->phase_on) {
        if (l->timer_ms >= l->on_ms) {
            l->timer_ms = 0;
            if (l->off_ms > 0) {
                l->phase_on = 0;
            }
        }
    } else {
        if (l->timer_ms >= l->off_ms) {
            l->timer_ms = 0;
            l->phase_on = 1;
        }
    }
}

static void led_pwm_update(void) {
    uint8_t g_duty, r_duty;

    if (++g_pwm_cnt >= PWM_STEPS) {
        g_pwm_cnt = 0;
    }

    if (g_link_ok) {
        g_duty = g_led[0].phase_on ? (uint8_t)(g_led[0].duty_pct >> 1) : 0;
        r_duty = g_led[1].phase_on ? (uint8_t)(g_led[1].duty_pct >> 1) : 0;
    } else {
        /* Waiting / ESP32 lost: Green OFF, Red fault blink */
        g_duty = 0;
        r_duty = g_fault_phase_on ? (uint8_t)(FAULT_RED_DUTY >> 1) : 0;
    }

    g_green_out = (g_pwm_cnt < g_duty) ? 1 : 0;
    g_red_out   = (g_pwm_cnt < r_duty) ? 1 : 0;
    drive_green_led(g_green_out);
    drive_red_led(g_red_out);
}

static void hw_init(void) {
    g_rst_sr_boot = RST_SR;
    RST_SR = 0x1F;

    CLK_CKDIVR  = 0x00;  /* 16 MHz HSI/1 */
    CLK_PCKENR1 = 0xFF;
    CLK_PCKENR2 = 0xFF;

    /* PA6 = MENU (pull-up ON). Leave PA3 as input (GND strap). */
    PA_DDR &= (uint8_t)~0x48;
    PA_CR1 |= 0x40;

    /* PB0..PB3 = pots (pull-ups OFF). PB4/PB5 unused.
     * PB6 = rocker, PB7 = SET (active-LOW inputs, pull-ups ON). */
    PB_DDR = 0x00;
    PB_CR1 = 0xC0;

    /* Leave PC4 as input (GND strap). */
    PC_DDR &= (uint8_t)~0x10;

    /* PD1 = SWIM (pull-up ON), PD2 = CYRF RST (HIGH=OFF), PD6 = RX3 (pull-up ON),
     * PD7 = Green LED (open-drain, boot OFF until HB). */
    PD_CR1 = 0x46;
    PD_ODR = 0x84;
    PD_DDR = 0x04;

    /* PG1 = Red LED (open-drain). Leave PG0 as input. */
    PG_CR1 &= (uint8_t)~0x02;
    PG_ODR |= 0x02;
    PG_DDR &= (uint8_t)~0x02;

    /* UART3: 8N1, write BRR2 BEFORE BRR1; RX interrupt prevents overrun @ 1 Mbit/s */
    UART3_CR1  = 0x00;
    UART3_BRR2 = UART3_BRR2_VAL;
    UART3_BRR1 = UART3_BRR1_VAL;
    UART3_CR2  = UART3_CR2_TEN | UART3_CR2_REN | UART3_CR2_RIEN;

    /* TIM4: 16 MHz / 128 = 125 kHz; ARR = 124 -> 1.000 ms tick */
    TIM4_PSCR = 0x07;
    TIM4_ARR  = 124;
    TIM4_EGR  = 0x01;
    TIM4_SR   = 0x00;
    TIM4_CR1  = TIM4_CR1_CEN;

    /* ADC2: right-aligned, fMASTER/6 = 2.67 MHz */
    ADC2_CR2 = ADC2_CR2_ALIGN;
    ADC2_CR1 = ADC2_CR1_START;
}

/* ── ADC2 helpers (read DRL before DRH!) ────────────────────────────────── */
static void adc2_start(uint8_t ch) {
    ADC2_CSR = ch;
    ADC2_CR1 = ADC2_CR1_START;
}

static uint16_t adc2_wait_read(void) {
    uint8_t drl, drh;
    while (!(ADC2_CSR & ADC2_CSR_EOC)) {
    }
    drl = ADC2_DRL;
    drh = ADC2_DRH;
    return (uint16_t)(((uint16_t)(drh & 0x03) << 8) | drl);
}

static void adc2_prime_initial(void) {
    uint8_t i;
    adc2_start(adc_ch_lut[0]);
    (void)adc2_wait_read();

    g_adc_cur[0] = g_adc_cur[1] = g_adc_cur[2] = g_adc_cur[3] = 0;
    for (i = 0; i < 8; i++) {
        adc2_start(adc_ch_lut[i & 3]);
        g_adc_cur[i & 3] += adc2_wait_read();
    }
    for (i = 0; i < 4; i++) {
        g_adc_prev[i] = g_adc_cur[i];
    }
}

/* ── Debounce (1 ms tick) ───────────────────────────────────────────────── */
static void debounce_update(debounce_t *db, uint8_t raw) {
    if (raw != db->state) {
        if (++db->count >= DEBOUNCE_MS) {
            db->state = raw;
            db->count = 0;
        }
    } else {
        db->count = 0;
    }
}

/* ── UART3 RX ISR (IRQ 21 on STM8S207) -> 64 B lock-free ring buffer ────── */
void uart3_rx_isr(void) __interrupt(21) {
    uint8_t sr = UART3_SR;
    uint8_t b  = UART3_DR;
    uint8_t next;
    if (sr & (UART3_SR_OR | UART3_SR_FE)) {
        g_rx_err_flag = 1;
        return;
    }
    if (sr & UART3_SR_RXNE) {
        next = (uint8_t)((g_rx_head + 1) & RX_RING_MASK);
        if (next != g_rx_tail) {
            g_rx_ring[g_rx_head] = b;
            g_rx_head = next;
        }
    }
}

/* ── Non-blocking UART3 RX state machine (drains ISR ring buffer) ───────── */
static void uart3_poll_rx(void) {
    uint8_t b, i;
    if (g_rx_err_flag) {
        g_rx_err_flag = 0;
        g_rx_state = RX_SYNC1;
    }
    while (g_rx_tail != g_rx_head && !g_cmd_pending) {
        b = g_rx_ring[g_rx_tail];
        g_rx_tail = (uint8_t)((g_rx_tail + 1) & RX_RING_MASK);

        switch (g_rx_state) {
            case RX_SYNC1:
                if (b == SYNC1) {
                    g_rx_state = RX_SYNC2;
                }
                break;

            case RX_SYNC2:
                if (b == SYNC2) {
                    g_rx_state = RX_MSG_ID;
                } else if (b != SYNC1) {
                    g_rx_state = RX_SYNC1;
                }
                break;

            case RX_MSG_ID:
                g_rx_id = b;
                g_rx_crc = crc8_step(0, b);
                g_rx_state = RX_LEN;
                break;

            case RX_LEN:
                g_rx_len = b;
                g_rx_crc = crc8_step(g_rx_crc, b);
                g_rx_idx = 0;
                if (g_rx_len > MAX_RX_PAYLOAD) {
                    g_rx_state = RX_SYNC1;
                } else if (g_rx_len == 0) {
                    g_rx_state = RX_CRC;
                } else {
                    g_rx_state = RX_PAYLOAD;
                }
                break;

            case RX_PAYLOAD:
                g_rx_buf[g_rx_idx++] = b;
                g_rx_crc = crc8_step(g_rx_crc, b);
                if (g_rx_idx >= g_rx_len) {
                    g_rx_state = RX_CRC;
                }
                break;

            case RX_CRC:
                g_rx_state = RX_SYNC1;
                if (b == g_rx_crc) {
                    g_cmd_id = g_rx_id;
                    g_cmd_len = g_rx_len;
                    for (i = 0; i < g_rx_len; i++) {
                        g_cmd_buf[i] = g_rx_buf[i];
                    }
                    g_cmd_pending = 1;
                }
                break;
        }
    }
}

/* ── UART3 TX helpers (called strictly between telemetry frames) ────────── */
static void uart3_putc(uint8_t b) {
    while (!(UART3_SR & UART3_SR_TXE)) {
    }
    UART3_DR = b;
}

static void uart3_flush_tx(void) {
    while (!(UART3_SR & UART3_SR_TC)) {
    }
}

static void send_frame(uint8_t msg_id, const uint8_t *payload, uint8_t len) {
    uint8_t crc = 0;
    uint8_t i;
    crc = crc8_step(crc, msg_id);
    crc = crc8_step(crc, len);
    uart3_putc(SYNC1);
    uart3_putc(SYNC2);
    uart3_putc(msg_id);
    uart3_putc(len);
    for (i = 0; i < len; i++) {
        crc = crc8_step(crc, payload[i]);
        uart3_putc(payload[i]);
    }
    uart3_putc(crc);
}

static void send_ack(uint8_t cmd_id, uint8_t status) {
    uint8_t p[2];
    p[0] = cmd_id;
    p[1] = status;
    send_frame(MSG_ACK, p, 2);
}

/* ── OPTBL check/enable + WWDG reset into ST UART3 ROM bootloader ───────── */
static uint8_t optbl_is_enabled(void) {
    return (REG8(OPTBL_ADDR) == 0x55 && REG8(OPTBL_NADDR) == 0xAA) ? 1 : 0;
}

static void send_status(void) {
    uint8_t p[13];
    uint8_t flags = 0;

    if (g_cyrf_enabled && g_link_ok) flags |= 0x01;
    if (g_link_ok)                   flags |= 0x02;
    if (g_green_out)                 flags |= 0x04;
    if (g_red_out)                   flags |= 0x08;
    if (optbl_is_enabled())          flags |= 0x10;
    if (traxxas_rf_is_binding())     flags |= 0x20;
    if (traxxas_rf_is_cyrf_ok())     flags |= 0x40;

    p[0]  = FW_VERSION_MAJOR;
    p[1]  = FW_VERSION_MINOR;
    p[2]  = flags;
    p[3]  = g_led[0].duty_pct;
    p[4]  = (uint8_t)(g_led[0].on_ms & 0xFF);
    p[5]  = (uint8_t)(g_led[0].on_ms >> 8);
    p[6]  = (uint8_t)(g_led[0].off_ms & 0xFF);
    p[7]  = (uint8_t)(g_led[0].off_ms >> 8);
    p[8]  = g_led[1].duty_pct;
    p[9]  = (uint8_t)(g_led[1].on_ms & 0xFF);
    p[10] = (uint8_t)(g_led[1].on_ms >> 8);
    p[11] = (uint8_t)(g_led[1].off_ms & 0xFF);
    p[12] = (uint8_t)(g_led[1].off_ms >> 8);

    send_frame(MSG_STATUS, p, 13);
}

static void enable_optbl_if_needed(void) {
    if (optbl_is_enabled()) {
        return;
    }
    FLASH_DUKR = 0xAE;
    FLASH_DUKR = 0x56;
    while (!(FLASH_IAPSR & FLASH_IAPSR_DUL)) {
    }

    FLASH_CR2  = FLASH_CR2_OPT;
    FLASH_NCR2 = FLASH_NCR2_NOPT;

    REG8(OPTBL_ADDR) = 0x55;
    while (!(FLASH_IAPSR & FLASH_IAPSR_EOP)) {
    }
    REG8(OPTBL_NADDR) = 0xAA;
    while (!(FLASH_IAPSR & FLASH_IAPSR_EOP)) {
    }

    FLASH_CR2   &= (uint8_t)~FLASH_CR2_OPT;
    FLASH_NCR2  |= (uint8_t)~FLASH_NCR2_NOPT;
    FLASH_IAPSR &= (uint8_t)~FLASH_IAPSR_DUL;
}

static void enter_rom_bootloader(void) {
    /* Solid amber cue while entering bootloader */
    __asm__("sim");
    drive_green_led(1);
    drive_red_led(1);
    drive_cyrf_pin(0);

    enable_optbl_if_needed();
    send_ack(CMD_ENTER_BOOT, ACK_OK);
    uart3_flush_tx();

    WWDG_CR = WWDG_CR_WDGA;
    while (1) {
    }
}

static int16_t clamp1000(int32_t v);

/* ── Command handler (any valid command refreshes ESP32 heartbeat!) ─────── */
static void handle_command(uint8_t id, const uint8_t *p, uint8_t len) {
    /* Refresh heartbeat watchdog on every valid CRC'd command */
    g_hb_age_ms = 0;
    if (!g_link_ok) {
        g_link_ok = 1;
        drive_cyrf_pin(g_cyrf_enabled);
        g_status_dirty = 1;
    }

    switch (id) {
        case CMD_HEARTBEAT:
            /* Quiet keepalive — no ACK needed */
            break;

        case CMD_SET_LED: {
            uint8_t idx, duty;
            if (len != 6 || p[0] > 1 || p[1] > 100) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            idx = p[0];
            duty = p[1];
            g_led[idx].duty_pct = duty;
            g_led[idx].on_ms    = (uint16_t)p[2] | ((uint16_t)p[3] << 8);
            g_led[idx].off_ms   = (uint16_t)p[4] | ((uint16_t)p[5] << 8);
            g_led[idx].phase_on = (duty > 0) ? 1 : 0;
            g_led[idx].timer_ms = 0;
            g_status_dirty = 1;
            send_ack(id, ACK_OK);
            break;
        }

        case CMD_SET_CYRF:
            if (len != 1) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            g_cyrf_enabled = p[0] ? 1 : 0;
            drive_cyrf_pin(g_cyrf_enabled);
            g_status_dirty = 1;
            send_ack(id, ACK_OK);
            break;

        case CMD_SET_MODE:
            if (len != 3 || p[0] > RF_MODE_TRX_TQI) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            if (p[0] != RF_MODE_SCAN_ONLY && g_rf_mode == RF_MODE_SCAN_ONLY) {
                g_thr_mode = THR_MODE_UNKNOWN; /* re-check 50/50 vs 70/30 neutral */
            }
            g_rf_mode      = p[0];
            g_rf_rx_num    = p[1];
            g_telem_div    = p[2] ? p[2] : 1;
            g_telem_cnt    = 0;
            g_cyrf_enabled = (g_rf_mode != RF_MODE_SCAN_ONLY) ? 1 : 0;
            traxxas_rf_set_mode(g_rf_mode, g_rf_rx_num);
            g_status_dirty = 1;
            send_ack(id, ACK_OK);
            break;

        case CMD_BIND:
            if (len != 1) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            traxxas_rf_set_bind(p[0] ? 1 : 0);
            g_status_dirty = 1;
            send_ack(id, ACK_OK);
            break;

        case CMD_SET_CAL: {
            if (len != 32) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            g_cal.st_min    = (uint16_t)p[0]  | ((uint16_t)p[1]  << 8);
            g_cal.st_mid    = (uint16_t)p[2]  | ((uint16_t)p[3]  << 8);
            g_cal.st_max    = (uint16_t)p[4]  | ((uint16_t)p[5]  << 8);
            g_cal.th_fwd    = (uint16_t)p[6]  | ((uint16_t)p[7]  << 8);
            g_cal.th_mid50  = (uint16_t)p[8]  | ((uint16_t)p[9]  << 8);
            g_cal.th_mid70  = (uint16_t)p[10] | ((uint16_t)p[11] << 8);
            g_cal.th_rev    = (uint16_t)p[12] | ((uint16_t)p[13] << 8);
            g_cal.th_window = (uint16_t)p[14] | ((uint16_t)p[15] << 8);
            g_cal.tr_min    = (uint16_t)p[16] | ((uint16_t)p[17] << 8);
            g_cal.tr_mid    = (uint16_t)p[18] | ((uint16_t)p[19] << 8);
            g_cal.tr_max    = (uint16_t)p[20] | ((uint16_t)p[21] << 8);
            g_cal.fn_min    = (uint16_t)p[22] | ((uint16_t)p[23] << 8);
            g_cal.fn_mid    = (uint16_t)p[24] | ((uint16_t)p[25] << 8);
            g_cal.fn_max    = (uint16_t)p[26] | ((uint16_t)p[27] << 8);
            g_cal.st_db     = p[28];
            g_cal.th_db     = p[29];
            g_cal.tr_db     = p[30];
            g_cal.fn_db     = p[31];
            g_thr_mode      = THR_MODE_UNKNOWN; /* re-arm 50/50 vs 70/30 detect */
            send_ack(id, ACK_OK);
            break;
        }

        case CMD_SET_MIX: {
            uint8_t idx;
            if (len != 8 || p[0] >= MAX_MIXES) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            idx = p[0];
            g_mixes[idx].ch     = p[1];
            g_mixes[idx].src    = p[2];
            g_mixes[idx].weight = (int8_t)p[3];
            g_mixes[idx].offset = (int8_t)p[4];
            g_mixes[idx].expo   = (int8_t)p[5];
            g_mixes[idx].op     = p[6];
            g_mixes[idx].gate   = p[7];
            if (idx + 1 > g_mix_count) {
                g_mix_count = idx + 1;
            }
            send_ack(id, ACK_OK);
            break;
        }

        case CMD_CLEAR_MIXES:
            g_mix_count = 0;
            send_ack(id, ACK_OK);
            break;

        case CMD_SET_EXT_IN: {
            uint8_t i;
            if (len != 12) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            for (i = 0; i < 6; i++) {
                g_ext_mpu[i] = (int16_t)((uint16_t)p[i * 2] | ((uint16_t)p[i * 2 + 1] << 8));
            }
            /* Quiet keepalive-style update (no ACK to preserve bandwidth at high rate) */
            break;
        }

        case CMD_GET_STATUS:
            send_status();
            break;

        case CMD_GET_INFO: {
            uint8_t info[16];
            uint8_t i;
            info[0] = FW_VERSION_MAJOR;
            info[1] = FW_VERSION_MINOR;
            info[2] = optbl_is_enabled();
            info[3] = g_rst_sr_boot;
            for (i = 0; i < 12; i++) {
                info[4 + i] = REG8(UID_ADDR + i);
            }
            send_frame(MSG_INFO, info, 16);
            break;
        }

        case CMD_ENTER_BOOT:
            if (len != 4 ||
                p[0] != BOOT_MAGIC_0 ||
                p[1] != BOOT_MAGIC_1 ||
                p[2] != BOOT_MAGIC_2 ||
                p[3] != BOOT_MAGIC_3) {
                send_ack(id, ACK_BAD_ARG);
                return;
            }
            enter_rom_bootloader();
            break;

        default:
            send_ack(id, ACK_UNKNOWN);
            break;
    }
}

/* ── Build 12-byte Option-B bit-packed fast frame (2-frame boxcar = 4x avg) */
static void build_telemetry_frame(void) {
    uint16_t st = (g_adc_cur[0] + g_adc_prev[0]) >> 2;
    uint16_t th = (g_adc_cur[1] + g_adc_prev[1]) >> 2;
    uint16_t tr = (g_adc_cur[2] + g_adc_prev[2]) >> 2;
    uint16_t fn = (g_adc_cur[3] + g_adc_prev[3]) >> 2;
    uint8_t btns = 0;
    uint8_t crc = 0;
    uint8_t i;

    if (g_db_rocker.state) btns |= 0x01;
    if (g_db_menu.state)   btns |= 0x02;
    if (g_db_set.state)    btns |= 0x04;
    if (g_link_ok)         btns |= 0x08;

    g_tx_buf[0]  = SYNC1;
    g_tx_buf[1]  = SYNC2;
    g_tx_buf[2]  = MSG_TELEMETRY;
    g_tx_buf[3]  = TELEM_PAYLOAD_LEN;
    g_tx_buf[4]  = g_seq++;
    g_tx_buf[5]  = (uint8_t)(st & 0xFF);
    g_tx_buf[6]  = (uint8_t)(th & 0xFF);
    g_tx_buf[7]  = (uint8_t)(tr & 0xFF);
    g_tx_buf[8]  = (uint8_t)(fn & 0xFF);
    g_tx_buf[9]  = (uint8_t)(((st >> 8) & 0x03) |
                             (((th >> 8) & 0x03) << 2) |
                             (((tr >> 8) & 0x03) << 4) |
                             (((fn >> 8) & 0x03) << 6));
    g_tx_buf[10] = btns;

    for (i = 2; i < 11; i++) {
        crc = crc8_step(crc, g_tx_buf[i]);
    }
    g_tx_buf[11] = crc;
}

/* ── Transmit 12-byte frame while interleaving 8 fresh ADC2 reads (bytes 0..7) */
static void send_and_sample_pipelined(void) {
    uint8_t i;

    g_adc_prev[0] = g_adc_cur[0];
    g_adc_prev[1] = g_adc_cur[1];
    g_adc_prev[2] = g_adc_cur[2];
    g_adc_prev[3] = g_adc_cur[3];
    g_adc_cur[0] = g_adc_cur[1] = g_adc_cur[2] = g_adc_cur[3] = 0;

    adc2_start(adc_ch_lut[0]);

    for (i = 0; i < TELEM_FRAME_LEN; i++) {
        while (!(UART3_SR & UART3_SR_TXE)) {
        }
        UART3_DR = g_tx_buf[i];

        if (i < 8) {
            /* 5.25 us conversion finishes well inside the 10 us byte slot */
            g_adc_cur[i & 3] += adc2_wait_read();
            if (i < 7) {
                adc2_start(adc_ch_lut[(i + 1) & 3]);
            }
        }
    }
}

/* ── 1 ms tick handler (debounce, LED blink, HB watchdog, 10 Hz status) ─── */
static void tick_1ms(void) {
    debounce_update(&g_db_rocker, (PB_IDR & 0x40) ? 0 : 1);
    debounce_update(&g_db_menu,   (PA_IDR & 0x40) ? 0 : 1);
    debounce_update(&g_db_set,    (PB_IDR & 0x80) ? 0 : 1);

    /* In Traxxas CYRF6936 mode, SET (PB7) is dedicated exclusively to binding:
     *   - press while already binding -> cancels bind immediately
     *   - hold >= 1000 ms while idle  -> starts bind */
    if (g_link_ok && g_rf_mode != RF_MODE_SCAN_ONLY) {
        if (g_db_set.state && !g_set_prev_state && traxxas_rf_is_binding()) {
            traxxas_rf_set_bind(0);
            g_set_bind_fired = 1;
            g_set_hold_ms = 0;
            g_status_dirty = 1;
        } else if (g_db_set.state) {
            if (!g_set_bind_fired && g_set_hold_ms < SET_BIND_HOLD_MS) {
                g_set_hold_ms++;
                if (g_set_hold_ms >= SET_BIND_HOLD_MS) {
                    traxxas_rf_set_bind(1);
                    g_set_bind_fired = 1;
                    g_status_dirty = 1;
                }
            }
        } else {
            g_set_hold_ms = 0;
            g_set_bind_fired = 0;
        }
    } else {
        g_set_hold_ms = 0;
        g_set_bind_fired = 0;
    }
    g_set_prev_state = g_db_set.state;

    led_tick_1ms(&g_led[0]);
    led_tick_1ms(&g_led[1]);

    /* Fault blink timer */
    g_fault_timer_ms++;
    if (g_fault_phase_on) {
        if (g_fault_timer_ms >= FAULT_RED_ON_MS) {
            g_fault_timer_ms = 0;
            g_fault_phase_on = 0;
        }
    } else {
        if (g_fault_timer_ms >= FAULT_RED_OFF_MS) {
            g_fault_timer_ms = 0;
            g_fault_phase_on = 1;
        }
    }

    /* ESP32 heartbeat watchdog (No Pulses: silence RF so RX triggers its failsafe) */
    if (g_hb_age_ms < HB_TIMEOUT_MS) {
        g_hb_age_ms++;
        if (g_hb_age_ms >= HB_TIMEOUT_MS && g_link_ok) {
            g_link_ok = 0;
            drive_cyrf_pin(0);
            g_fault_phase_on = 1;
            g_fault_timer_ms = 0;
            g_status_dirty = 1;
        }
    }

    if (++g_status_div_ms >= STATUS_PERIOD_MS) {
        g_status_div_ms = 0;
        g_status_dirty = 1;
    }
}

/* ── On-STM8 EdgeTX-compatible mixer (used when CYRF6936 RF active) ────── */
static int16_t clamp1000(int32_t v) {
    if (v < -1000) return -1000;
    if (v >  1000) return  1000;
    return (int16_t)v;
}

static int16_t map_pot_norm(uint16_t raw, uint16_t min_r, uint16_t mid_r, uint16_t max_r, uint8_t db) {
    int32_t d = (int32_t)raw - (int32_t)mid_r;
    int32_t span;
    if (d > -(int32_t)db && d < (int32_t)db) return 0;
    if (d > 0) {
        span = (int32_t)max_r - (int32_t)mid_r;
        return (span > 0) ? clamp1000((d * 1000L) / span) : 0;
    }
    span = (int32_t)mid_r - (int32_t)min_r;
    return (span > 0) ? clamp1000((d * 1000L) / span) : 0;
}

static int16_t map_throttle_norm(uint16_t raw) {
    int32_t d50, d70, d, span;
    uint16_t mid;
    if (g_thr_mode == THR_MODE_UNKNOWN) {
        d50 = (int32_t)raw - (int32_t)g_cal.th_mid50;
        d70 = (int32_t)raw - (int32_t)g_cal.th_mid70;
        if (d50 < 0) d50 = -d50;
        if (d70 < 0) d70 = -d70;
        if (d50 <= (int32_t)g_cal.th_window) {
            g_thr_mode = THR_MODE_50_50;
        } else if (d70 <= (int32_t)g_cal.th_window) {
            g_thr_mode = THR_MODE_70_30;
        } else {
            return 0; /* safety lock until trigger sits inside a neutral window */
        }
    }
    mid = (g_thr_mode == THR_MODE_70_30) ? g_cal.th_mid70 : g_cal.th_mid50;
    /* TQi throttle: low voltage = forward, high voltage = reverse */
    d = (int32_t)mid - (int32_t)raw;
    if (d > -(int32_t)g_cal.th_db && d < (int32_t)g_cal.th_db) return 0;
    if (d > 0) {
        span = (int32_t)mid - (int32_t)g_cal.th_fwd;
        return (span > 0) ? clamp1000((d * 1000L) / span) : 0;
    }
    span = (int32_t)g_cal.th_rev - (int32_t)mid;
    return (span > 0) ? clamp1000((d * 1000L) / span) : 0;
}

static int16_t apply_expo_i(int16_t x, int8_t expo) {
    int32_t xf, x3;
    if (expo == 0) return x;
    xf = x;
    x3 = (xf * xf) / 1000L;
    x3 = (x3 * xf) / 1000L;
    return clamp1000(((int32_t)(100 - expo) * xf + (int32_t)expo * x3) / 100L);
}

static uint8_t gate_open_i(uint8_t gate) {
    switch (gate) {
        case 1: return g_db_rocker.state;
        case 2: return (uint8_t)!g_db_rocker.state;
        case 3: return g_db_menu.state;
        case 4: return (g_rf_mode == RF_MODE_SCAN_ONLY) ? g_db_set.state : 0;
        default: return 1;
    }
}

static void eval_stm8_mixes(int16_t out_ch[6]) {
    int16_t src[15];
    int32_t acc[6] = {0, 0, 0, 0, 0, 0};
    uint8_t i;
    uint16_t st = (g_adc_cur[0] + g_adc_prev[0]) >> 2;
    uint16_t th = (g_adc_cur[1] + g_adc_prev[1]) >> 2;
    uint16_t tr = (g_adc_cur[2] + g_adc_prev[2]) >> 2;
    uint16_t fn = (g_adc_cur[3] + g_adc_prev[3]) >> 2;

    src[0] = 0;
    src[1] = map_pot_norm(st, g_cal.st_min, g_cal.st_mid, g_cal.st_max, g_cal.st_db);
    src[2] = map_throttle_norm(th);
    src[3] = map_pot_norm(tr, g_cal.tr_min, g_cal.tr_mid, g_cal.tr_max, g_cal.tr_db);
    src[4] = map_pot_norm(fn, g_cal.fn_min, g_cal.fn_mid, g_cal.fn_max, g_cal.fn_db);
    src[5] = g_db_rocker.state ? 1000 : -1000;
    src[6] = g_db_menu.state   ? 1000 : -1000;
    /* In Traxxas mode, SET is dedicated exclusively to binding */
    src[7] = (g_rf_mode == RF_MODE_SCAN_ONLY && g_db_set.state) ? 1000 : -1000;
    src[8] = 1000;
    for (i = 0; i < 6; i++) {
        src[9 + i] = g_ext_mpu[i];
    }

    for (i = 0; i < g_mix_count; i++) {
        const mix_line_t *ml = &g_mixes[i];
        int16_t s;
        int32_t val;
        if (ml->ch >= 6 || ml->src >= 15) continue;
        if (!gate_open_i(ml->gate)) continue;
        s = apply_expo_i(src[ml->src], ml->expo);
        val = ((int32_t)s * ml->weight) / 100L + (int32_t)ml->offset * 10L;
        if (ml->op == 0)      acc[ml->ch] += val;
        else if (ml->op == 2) acc[ml->ch] = val;
        else if (ml->op == 1) acc[ml->ch] = (acc[ml->ch] * val) / 1000L;
    }

    for (i = 0; i < 6; i++) {
        out_ch[i] = clamp1000(acc[i]);
    }
}

/* ── Main loop ──────────────────────────────────────────────────────────── */
void main(void) {
    int16_t rf_ch[6];
    uint8_t prev_binding = 0;

    hw_init();
    traxxas_rf_init();
    __asm__("rim");

    g_db_rocker.state = (PB_IDR & 0x40) ? 0 : 1;
    g_db_menu.state   = (PA_IDR & 0x40) ? 0 : 1;
    g_db_set.state    = (PB_IDR & 0x80) ? 0 : 1;

    adc2_prime_initial();
    build_telemetry_frame();

    while (1) {
        if (++g_telem_cnt >= g_telem_div) {
            g_telem_cnt = 0;
            build_telemetry_frame();
            send_and_sample_pipelined();
        } else {
            /* RF-priority mode: keep UART quiet, keep ADC fresh & CYRF timing tight */
            uart3_poll_rx();
            if (g_rf_mode != RF_MODE_SCAN_ONLY) {
                static uint8_t s_rr = 0;
                uint8_t idx = (uint8_t)(s_rr & 3);
                adc2_start(adc_ch_lut[idx]);
                g_adc_prev[idx] = g_adc_cur[idx];
                g_adc_cur[idx]  = (uint16_t)(adc2_wait_read() << 1);
                s_rr++;
            }
        }

        if (g_link_ok && g_rf_mode != RF_MODE_SCAN_ONLY) {
            eval_stm8_mixes(rf_ch);
            traxxas_rf_poll(rf_ch);
            if (traxxas_rf_is_binding() != prev_binding) {
                prev_binding = traxxas_rf_is_binding();
                g_status_dirty = 1;
            }
        }

        led_pwm_update();

        if (TIM4_SR & TIM4_SR_UIF) {
            TIM4_SR = 0x00;
            tick_1ms();
        }

        uart3_poll_rx();
        if (g_cmd_pending) {
            g_cmd_pending = 0;
            handle_command(g_cmd_id, g_cmd_buf, g_cmd_len);
        }

        if (g_status_dirty) {
            g_status_dirty = 0;
            send_status();
        }
    }
}
