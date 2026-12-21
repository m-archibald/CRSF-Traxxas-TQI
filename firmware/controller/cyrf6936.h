#ifndef CYRF6936_H
#define CYRF6936_H

#include <stdint.h>

/* CYRF6936 Register Addresses (from Cypress datasheet / Multi-Module iface_cyrf6936.h) */
#define CYRF_00_CHANNEL        0x00
#define CYRF_01_TX_LENGTH      0x01
#define CYRF_02_TX_CTRL        0x02
#define CYRF_03_TX_CFG         0x03
#define CYRF_04_TX_IRQ_STATUS  0x04
#define CYRF_05_RX_CTRL        0x05
#define CYRF_06_RX_CFG         0x06
#define CYRF_07_RX_IRQ_STATUS  0x07
#define CYRF_08_RX_STATUS      0x08
#define CYRF_09_RX_COUNT       0x09
#define CYRF_0A_RX_LENGTH      0x0A
#define CYRF_0B_PWR_CTRL       0x0B
#define CYRF_0C_XTAL_CTRL      0x0C
#define CYRF_0D_IO_CFG         0x0D
#define CYRF_0E_GPIO_CTRL      0x0E
#define CYRF_0F_XACT_CFG       0x0F
#define CYRF_10_FRAMING_CFG    0x10
#define CYRF_11_DATA32_THOLD   0x11
#define CYRF_12_DATA64_THOLD   0x12
#define CYRF_13_RSSI           0x13
#define CYRF_14_EOP_CTRL       0x14
#define CYRF_15_CRC_SEED_LSB   0x15
#define CYRF_16_CRC_SEED_MSB   0x16
#define CYRF_1B_TX_OFFSET_LSB  0x1B
#define CYRF_1C_TX_OFFSET_MSB  0x1C
#define CYRF_1D_MODE_OVERRIDE  0x1D
#define CYRF_1E_RX_OVERRIDE    0x1E
#define CYRF_20_TX_BUFFER      0x20
#define CYRF_21_RX_BUFFER      0x21
#define CYRF_22_SOP_CODE       0x22
#define CYRF_25_MFG_ID         0x25
#define CYRF_26_XTAL_CFG       0x26
#define CYRF_28_CLK_EN         0x28
#define CYRF_29_RX_ABORT       0x29
#define CYRF_32_AUTO_CAL_TIME  0x32
#define CYRF_35_AUTOCAL_OFFSET 0x35

#define CYRF_TXRX_OFF          0
#define CYRF_TX_EN             1
#define CYRF_RX_EN             2

#define CYRF_POWER_BIND        0x00 /* -35 dBm */
#define CYRF_POWER_HIGH        0x07 /*  +4 dBm */

/* 16-bit 1 MHz timer helper (defined in main.c / cyrf6936.c via TIM2) */
void     tim2_init_1mhz(void);
uint16_t tim2_now_us(void);
void     delay_us(uint16_t us);

/* Hardware SPI & CYRF6936 control (PC5/6/7, CS=PE5, RST=PD2) */
void     cyrf_hw_init(void);
uint8_t  cyrf_reset(void);
void     cyrf_power_down_rst(void);

void     cyrf_write_reg(uint8_t addr, uint8_t data);
uint8_t  cyrf_read_reg(uint8_t addr);
void     cyrf_write_multi(uint8_t addr, const uint8_t *data, uint8_t len);
void     cyrf_read_multi(uint8_t addr, uint8_t *data, uint8_t len);

void     cyrf_set_txrx_mode(uint8_t mode);
void     cyrf_set_channel(uint8_t ch);
void     cyrf_set_crc_seed(uint8_t lsb, uint8_t msb);
void     cyrf_set_sop_index(uint8_t idx);
void     cyrf_set_power(uint8_t cfg_bits, uint8_t pwr);
void     cyrf_write_packet_len(const uint8_t *buf, uint8_t len);
void     cyrf_read_packet_len(uint8_t *buf, uint8_t len);
void     cyrf_abort_rx(void);

void     cyrf_read_mfg_id_hw(uint8_t id[6]);
uint8_t  cyrf_find_best_channel(uint8_t min_ch, uint8_t max_ch);

#endif /* CYRF6936_H */
