/*
 * Traxxas CYRF6936 protocol state machine for STM8S207S8T6C
 * Ported from pascallanger/DIY-Multiprotocol-TX-Module/Multiprotocol/TRAXXAS_cyrf6936.ino (GPLv3).
 *
 * Supports:
 *   RF_MODE_TRX_TQ2 (1): 100 Hz (10,000 us), 6 ch, native bind (0x2B/0x22)
 *   RF_MODE_TRX_TQ1 (2): ~50.3 Hz (7,100/12,800 us), 4 ch, native bind (0x04)
 *   RF_MODE_TRX_TQI (3): experimental 100 Hz, 6 ch, 0x02 bind + 0x01/0x07 frames
 *                        (from capture notes; verify against real #6518/#6533 RX!)
 *
 * EEPROM map (0x4000..0x404F, 1.5 KB true EEPROM on STM8S207S8):
 *   0x4000       : magic 0x5A (CYRF MFG ID cached)
 *   0x4001..4006 : cyrfmfg_id[6]
 *   0x4010..403F : 16 bind slots x 3 bytes (rx_id[0], rx_id[1], sop_idx)
 *   0x4040..404F : 16 saved RF data channels (1 byte per rx_num)
 */

#include "traxxas_rf.h"
#include "cyrf6936.h"
#include "stm8s207.h"

#define EE_MFG_MAGIC_ADDR  (EEPROM_BASE + 0x00)
#define EE_MFG_ID_ADDR     (EEPROM_BASE + 0x01)
#define EE_BIND_BASE_ADDR  (EEPROM_BASE + 0x10)
#define EE_CHAN_BASE_ADDR  (EEPROM_BASE + 0x40)
#define EE_MFG_MAGIC_VAL   0x5A

#define TRX_BIND_CH        0x2B
#define TRX_CHECK_CH       0x22
#define TRX_TQ1_BIND_CH    0x04
#define TRX_TQ1_CHECK_CH   0x34
#define TRX_PKT_SIZE       16

enum {
    PH_BIND_PREP_RX = 0,
    PH_BIND_RX,
    PH_BIND_TX1,
    PH_PREP_RX,
    PH_RX,
    PH_PREP_DATA,
    PH_DATA,
    PH_TQ1_BIND,
    PH_TQ1_DATA1,
    PH_TQ1_DATA2
};

static uint8_t  g_mode       = RF_MODE_SCAN_ONLY;
static uint8_t  g_rx_num     = 0;
static uint8_t  g_cyrf_ok    = 0;
static uint8_t  g_binding    = 0;
static uint8_t  g_phase      = PH_PREP_DATA;
static uint8_t  g_pkt_cnt    = 0;
static uint8_t  g_bind_cnt   = 0;
static uint8_t  g_data_ch    = 0x05;
static uint8_t  g_tqi_telem_toggle = 0;

static uint8_t  g_mfg_id[6];
static uint8_t  g_pkt[TRX_PKT_SIZE];
static uint16_t g_last_us    = 0;
static uint16_t g_wait_us    = 10000;

/* ── EEPROM helpers ─────────────────────────────────────────────────────── */
static void ee_unlock(void) {
    if (FLASH_IAPSR & FLASH_IAPSR_DUL) return;
    FLASH_DUKR = 0xAE;
    FLASH_DUKR = 0x56;
    while (!(FLASH_IAPSR & FLASH_IAPSR_DUL)) {
    }
}

static void ee_lock(void) {
    FLASH_IAPSR &= (uint8_t)~FLASH_IAPSR_DUL;
}

static void ee_write_byte(uint16_t addr, uint8_t val) {
    if (REG8(addr) == val) return;
    ee_unlock();
    REG8(addr) = val;
    while (!(FLASH_IAPSR & FLASH_IAPSR_EOP)) {
    }
    ee_lock();
}

static void load_or_cache_mfg_id(void) {
    uint8_t i;
    if (REG8(EE_MFG_MAGIC_ADDR) == EE_MFG_MAGIC_VAL) {
        for (i = 0; i < 6; i++) {
            g_mfg_id[i] = REG8(EE_MFG_ID_ADDR + i);
        }
        return;
    }
    cyrf_read_mfg_id_hw(g_mfg_id);
    for (i = 0; i < 6; i++) {
        ee_write_byte((uint16_t)(EE_MFG_ID_ADDR + i), g_mfg_id[i]);
    }
    ee_write_byte(EE_MFG_MAGIC_ADDR, EE_MFG_MAGIC_VAL);
}

static void bind_save_rx(uint8_t rx_num, uint8_t id0, uint8_t id1, uint8_t sop_idx, uint8_t ch) {
    uint16_t base = (uint16_t)(EE_BIND_BASE_ADDR + (rx_num & 0x0F) * 3);
    ee_write_byte(base + 0, id0);
    ee_write_byte(base + 1, id1);
    ee_write_byte(base + 2, sop_idx);
    ee_write_byte((uint16_t)(EE_CHAN_BASE_ADDR + (rx_num & 0x0F)), ch);
}

static void bind_load_rx(uint8_t rx_num, uint8_t *id0, uint8_t *id1, uint8_t *sop_idx) {
    uint16_t base = (uint16_t)(EE_BIND_BASE_ADDR + (rx_num & 0x0F) * 3);
    *id0     = REG8(base + 0);
    *id1     = REG8(base + 1);
    *sop_idx = REG8(base + 2);
}

/* ── Channel scaling helpers ────────────────────────────────────────────── */
static uint16_t scale_tq2(int16_t norm) {
    /* -1000..0..+1000 -> 500..750..1000 (matches convert_channel_16b_nolimit(i, 500, 1000)) */
    int32_t v = 750 + (int32_t)norm / 4;
    if (v < 450) v = 450;
    if (v > 1050) v = 1050;
    return (uint16_t)v;
}

static uint16_t scale_tq1(int16_t norm) {
    /* -1000..0..+1000 -> 1000..1500..2000 (matches convert_channel_ppm) */
    int32_t v = 1500 + (int32_t)norm / 2;
    if (v < 900) v = 900;
    if (v > 2100) v = 2100;
    return (uint16_t)v;
}

/* ── CYRF register presets ──────────────────────────────────────────────── */
static void config_init_regs(uint8_t mode) {
    cyrf_write_reg(CYRF_32_AUTO_CAL_TIME, 0x3C);
    cyrf_write_reg(CYRF_35_AUTOCAL_OFFSET, 0x14);
    cyrf_write_reg(CYRF_1B_TX_OFFSET_LSB, 0x55);
    cyrf_write_reg(CYRF_1C_TX_OFFSET_MSB, 0x05);
    cyrf_write_reg(CYRF_28_CLK_EN, 0x02);

    if (mode == RF_MODE_TRX_TQ1) {
        cyrf_write_reg(CYRF_26_XTAL_CFG, 0x08);
        cyrf_write_reg(CYRF_06_RX_CFG, 0x48);
        cyrf_write_reg(CYRF_0F_XACT_CFG, 0x21);
        cyrf_write_reg(CYRF_03_TX_CFG, 0x0C);
        cyrf_set_sop_index(0);
        cyrf_set_txrx_mode(CYRF_TX_EN);
        cyrf_write_reg(CYRF_0F_XACT_CFG, 0x21);
    } else {
        /* TQ2 and experimental TQi share physical layer config */
        cyrf_write_reg(CYRF_03_TX_CFG, (uint8_t)(0x08 | CYRF_POWER_BIND));
        cyrf_write_reg(CYRF_0B_PWR_CTRL, 0x00);
        cyrf_write_reg(CYRF_06_RX_CFG, (uint8_t)(0x88 | 0x02));
        cyrf_write_reg(CYRF_1E_RX_OVERRIDE, 0x08);
    }
}

static void config_bind_chan(void) {
    cyrf_set_sop_index(0);
    cyrf_set_crc_seed(0x5A, 0x5A);
    cyrf_set_channel(TRX_BIND_CH);
}

static void config_check_chan(void) {
    cyrf_set_channel(TRX_CHECK_CH);
    cyrf_set_sop_index(9);
    cyrf_set_crc_seed(0xA5, 0xA5);
}

static void config_data_chan(void) {
    uint8_t id0, id1, sop;
    bind_load_rx(g_rx_num, &id0, &id1, &sop);
    cyrf_set_channel(g_data_ch);
    cyrf_set_crc_seed((uint8_t)(g_mfg_id[0] - id0), (uint8_t)(g_mfg_id[1] - id1));
    cyrf_set_sop_index((uint8_t)(sop % 20));
    cyrf_set_txrx_mode(CYRF_TX_EN);
}

/* ── Packet builders ────────────────────────────────────────────────────── */
static void send_tq2_or_tqi_data(const int16_t ch_norm[6]) {
    uint8_t i;
    uint16_t v;

    if (g_mode == RF_MODE_TRX_TQI) {
        /* Alternate normal (0x01) and telemetry request (0x07) per capture notes */
        g_pkt[0] = g_tqi_telem_toggle ? 0x07 : 0x01;
        g_tqi_telem_toggle ^= 1;
    } else {
        g_pkt[0] = 0x01;
    }
    g_pkt[1] = 0x00;

    for (i = 0; i < 6; i++) {
        v = scale_tq2(ch_norm[i]);
        g_pkt[2 + i * 2] = (uint8_t)(v >> 8);
        g_pkt[3 + i * 2] = (uint8_t)(v & 0xFF);
    }
    g_pkt[14] = 0x00;
    g_pkt[15] = 0x00;

    cyrf_set_power(0x08, g_binding ? CYRF_POWER_BIND : CYRF_POWER_HIGH);
    cyrf_write_packet_len(g_pkt, TRX_PKT_SIZE);
}

static void send_tq1_pkt(const int16_t ch_norm[6]) {
    uint8_t len, i, x = 0;
    uint16_t v;

    g_pkt[1] = g_mfg_id[0];
    g_pkt[2] = g_mfg_id[1];
    g_pkt[3] = g_mfg_id[2];
    g_pkt[4] = (uint8_t)(g_mfg_id[3] + g_rx_num);

    if (g_binding) {
        len = 8;
        g_pkt[0] = 0x2A;
        g_pkt[5] = 0xA0;
        g_pkt[6] = (uint8_t)(TRX_TQ1_BIND_CH - 1);
    } else {
        len = 16;
        g_pkt[0] = 0x02;
        g_pkt[5] = 0xA2;
        for (i = 0; i < 4; i++) {
            v = scale_tq1(ch_norm[i]);
            g_pkt[6 + i * 2] = (uint8_t)(v & 0xFF);
            g_pkt[7 + i * 2] = (uint8_t)(v >> 8);
        }
        g_pkt[14] = (uint8_t)(g_data_ch - 1);
    }

    for (i = 0; i < len - 1; i++) {
        x ^= g_pkt[i];
    }
    g_pkt[len - 1] = x;

    cyrf_set_power(0x08, g_binding ? CYRF_POWER_BIND : CYRF_POWER_HIGH);
    cyrf_write_packet_len(g_pkt, len);
}

/* ── Public API ─────────────────────────────────────────────────────────── */
void traxxas_rf_init(void) {
    tim2_init_1mhz();
    cyrf_hw_init();
    g_mode = RF_MODE_SCAN_ONLY;
    g_cyrf_ok = 0;
    g_binding = 0;
}

uint8_t traxxas_rf_set_mode(uint8_t mode, uint8_t rx_num) {
    g_rx_num = (uint8_t)(rx_num & 0x0F);
    g_binding = 0;

    if (mode == RF_MODE_SCAN_ONLY || mode > RF_MODE_TRX_TQI) {
        g_mode = RF_MODE_SCAN_ONLY;
        cyrf_power_down_rst();
        return 1;
    }

    g_mode = mode;
    g_cyrf_ok = cyrf_reset();
    if (!g_cyrf_ok) {
        return 0;
    }

    config_init_regs(g_mode);
    load_or_cache_mfg_id();

    if (g_mode == RF_MODE_TRX_TQ1) {
        g_data_ch = 0x0B; /* matches TRAXXAS_cyrf6936.ino default */
        g_phase = PH_TQ1_DATA1;
    } else {
        uint8_t saved = REG8(EE_CHAN_BASE_ADDR + g_rx_num);
        g_data_ch = (saved >= 0x02 && saved <= 0x21) ? saved : cyrf_find_best_channel(0x02, 0x21);
        g_phase = PH_PREP_DATA;
    }

    g_last_us = tim2_now_us();
    g_wait_us = 500;
    return 1;
}

void traxxas_rf_set_bind(uint8_t enable) {
    if (g_mode == RF_MODE_SCAN_ONLY || !g_cyrf_ok) {
        g_binding = 0;
        return;
    }
    if (!enable) {
        g_binding = 0;
        g_phase = (g_mode == RF_MODE_TRX_TQ1) ? PH_TQ1_DATA1 : PH_PREP_DATA;
        g_wait_us = 500;
        g_last_us = tim2_now_us();
        return;
    }

    g_binding = 1;
    g_bind_cnt = 100;
    if (g_mode == RF_MODE_TRX_TQ1) {
        g_phase = PH_TQ1_BIND;
    } else {
        g_data_ch = cyrf_find_best_channel(0x02, 0x21);
        g_phase = PH_BIND_PREP_RX;
    }
    g_last_us = tim2_now_us();
    g_wait_us = 500;
}

void traxxas_rf_poll(const int16_t ch_norm[6]) {
    uint16_t now;
    uint8_t status, len, id0, id1, sop, i;

    if (g_mode == RF_MODE_SCAN_ONLY || !g_cyrf_ok) {
        return;
    }

    now = tim2_now_us();
    if ((uint16_t)(now - g_last_us) < g_wait_us) {
        return;
    }
    g_last_us = now;

    switch (g_phase) {
        case PH_BIND_PREP_RX:
        case PH_PREP_RX:
            if (g_phase == PH_BIND_PREP_RX) {
                config_bind_chan();
            } else {
                config_check_chan();
            }
            cyrf_set_txrx_mode(CYRF_RX_EN);
            cyrf_write_reg(CYRF_05_RX_CTRL, 0x83);
            g_pkt_cnt = 100;
            g_phase++;
            g_wait_us = 7000;
            break;

        case PH_BIND_RX:
        case PH_RX:
            status = cyrf_read_reg(CYRF_07_RX_IRQ_STATUS);
            if ((status & 0x03) == 0x02) {
                status |= cyrf_read_reg(CYRF_07_RX_IRQ_STATUS);
            }
            cyrf_write_reg(CYRF_07_RX_IRQ_STATUS, 0x80); /* RXOW before buffer read */
            if ((status & 0x07) == 0x02) {
                len = cyrf_read_reg(CYRF_09_RX_COUNT);
                if (len == TRX_PKT_SIZE) {
                    cyrf_read_packet_len(g_pkt, TRX_PKT_SIZE);
                    if (g_phase == PH_BIND_RX) {
                        bind_save_rx(g_rx_num, g_pkt[1], g_pkt[2], g_pkt[7], g_data_ch);
                    } else {
                        bind_load_rx(g_rx_num, &id0, &id1, &sop);
                        if (id0 != g_pkt[1] || id1 != g_pkt[2] || sop != g_pkt[7]) {
                            g_phase = PH_PREP_DATA;
                            g_wait_us = 2500;
                            break;
                        }
                    }
                    for (i = 0; i < 6; i++) {
                        g_pkt[1 + i] = g_mfg_id[i];
                    }
                    g_pkt[8]  = (uint8_t)(g_data_ch - 1);
                    g_pkt[10] = 0x01;
                    if (g_mode == RF_MODE_TRX_TQI) {
                        /* Per TQi capture notes in TRAXXAS_cyrf6936.ino */
                        g_pkt[7]  = 0x00;
                        g_pkt[11] = 0x02;
                        g_pkt[12] = 0x00;
                        g_pkt[13] = 0x51;
                    }
                    g_pkt_cnt = 12;
                    cyrf_set_txrx_mode(CYRF_TX_EN);
                    g_phase = PH_BIND_TX1;
                    g_wait_us = 10000;
                    break;
                }
            }
            if (g_phase == PH_BIND_RX) {
                if (--g_pkt_cnt == 0) {
                    cyrf_abort_rx();
                    if (--g_bind_cnt != 0) {
                        g_phase = PH_BIND_PREP_RX;
                    } else {
                        g_binding = 0;
                        g_phase = PH_PREP_DATA;
                    }
                }
                g_wait_us = 700;
                break;
            }
            cyrf_abort_rx();
            g_phase = PH_PREP_DATA;
            g_wait_us = 2500;
            break;

        case PH_BIND_TX1:
            cyrf_write_packet_len(g_pkt, TRX_PKT_SIZE);
            if (--g_pkt_cnt == 0) {
                g_binding = 0;
                g_phase = PH_PREP_DATA;
            }
            g_wait_us = 10000;
            break;

        case PH_PREP_DATA:
            config_data_chan();
            g_phase = PH_DATA;
            g_wait_us = 500;
            break;

        case PH_DATA:
            send_tq2_or_tqi_data(ch_norm);
            g_phase = PH_PREP_RX;
            g_wait_us = 1000;
            break;

        case PH_TQ1_BIND:
            if (g_bind_cnt) {
                cyrf_set_channel(TRX_TQ1_BIND_CH);
                send_tq1_pkt(ch_norm);
                g_bind_cnt--;
                if (g_bind_cnt == 0) {
                    g_binding = 0;
                    g_phase = PH_TQ1_DATA1;
                }
            }
            g_wait_us = 10000;
            break;

        case PH_TQ1_DATA1:
            cyrf_set_channel(TRX_TQ1_CHECK_CH);
            send_tq1_pkt(ch_norm);
            g_phase = PH_TQ1_DATA2;
            g_wait_us = 7100;
            break;

        case PH_TQ1_DATA2:
            cyrf_set_channel(g_data_ch);
            send_tq1_pkt(ch_norm);
            g_phase = PH_TQ1_DATA1;
            g_wait_us = 12800;
            break;

        default:
            g_phase = PH_PREP_DATA;
            g_wait_us = 1000;
            break;
    }
}

uint8_t traxxas_rf_is_binding(void) { return g_binding; }
uint8_t traxxas_rf_is_cyrf_ok(void) { return g_cyrf_ok; }
uint8_t traxxas_rf_get_mode(void)   { return g_mode; }
