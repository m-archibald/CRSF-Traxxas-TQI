/*
 * CYRF6936 SPI driver for Traxxas TQi (XVE-SA10044 / STM8S207S8T6C)
 * Pins: SCK=PC5, MOSI=PC6, MISO=PC7, CS=PE5 (active-LOW), RST=PD2 (active-HIGH)
 * Adapted from pascallanger/DIY-Multiprotocol-TX-Module (GPLv3).
 */

#include "cyrf6936.h"
#include "stm8s207.h"

/* Exact SOP code table from Multi-Module CYRF6936_SPI.ino */
static const uint8_t g_sop_codes[20][8] = {
    {0x3C, 0x37, 0xCC, 0x91, 0xE2, 0xF8, 0xCC, 0x91}, /* 00: bind */
    {0x9B, 0xC5, 0xA1, 0x0F, 0xAD, 0x39, 0xA2, 0x0F},
    {0xEF, 0x64, 0xB0, 0x2A, 0xD2, 0x8F, 0xB1, 0x2A},
    {0x66, 0xCD, 0x7C, 0x50, 0xDD, 0x26, 0x7C, 0x50},
    {0x5C, 0xE1, 0xF6, 0x44, 0xAD, 0x16, 0xF6, 0x44},
    {0x5A, 0xCC, 0xAE, 0x46, 0xB6, 0x31, 0xAE, 0x46},
    {0xA1, 0x78, 0xDC, 0x3C, 0x9E, 0x82, 0xDC, 0x3C},
    {0xB9, 0x8E, 0x19, 0x74, 0x6F, 0x65, 0x18, 0x74},
    {0xDF, 0xB1, 0xC0, 0x49, 0x62, 0xDF, 0xC1, 0x49},
    {0x97, 0xE5, 0x14, 0x72, 0x7F, 0x1A, 0x14, 0x72}, /* 09: check */
    {0x82, 0xC7, 0x90, 0x36, 0x21, 0x03, 0xFF, 0x17},
    {0xE2, 0xF8, 0xCC, 0x91, 0x3C, 0x37, 0xCC, 0x91},
    {0xAD, 0x39, 0xA2, 0x0F, 0x9B, 0xC5, 0xA1, 0x0F},
    {0xD2, 0x8F, 0xB1, 0x2A, 0xEF, 0x64, 0xB0, 0x2A},
    {0xDD, 0x26, 0x7C, 0x50, 0x66, 0xCD, 0x7C, 0x50},
    {0xAD, 0x16, 0xF6, 0x44, 0x5C, 0xE1, 0xF6, 0x44},
    {0xB6, 0x31, 0xAE, 0x46, 0x5A, 0xCC, 0xAE, 0x46},
    {0x9E, 0x82, 0xDC, 0x3C, 0xA1, 0x78, 0xDC, 0x3C},
    {0x6F, 0x65, 0x18, 0x74, 0xB9, 0x8E, 0x19, 0x74},
    {0x62, 0xDF, 0xC1, 0x49, 0xDF, 0xB1, 0xC0, 0x49},
};

/* ── TIM2 1 MHz microsecond timebase ────────────────────────────────────── */
void tim2_init_1mhz(void) {
    TIM2_PSCR = 4;    /* 16 MHz / 2^4 = 1.000 MHz */
    TIM2_ARRH = 0xFF;
    TIM2_ARRL = 0xFF;
    TIM2_EGR  = 0x01; /* apply prescaler immediately */
    TIM2_CR1  = TIM2_CR1_CEN;
}

uint16_t tim2_now_us(void) {
    /* RM0016: MUST read CNTRH before CNTRL to latch 16-bit value atomically */
    uint8_t hi = TIM2_CNTRH;
    uint8_t lo = TIM2_CNTRL;
    return (uint16_t)(((uint16_t)hi << 8) | lo);
}

void delay_us(uint16_t us) {
    uint16_t start = tim2_now_us();
    while ((uint16_t)(tim2_now_us() - start) < us) {
    }
}

/* ── Low-level SPI (2 MHz @ 16 MHz HSI, mode 0) ─────────────────────────── */
#define CS_LOW()  (PE_ODR &= (uint8_t)~0x20)
#define CS_HIGH() (PE_ODR |= 0x20)
#define RST_HI()  (PD_ODR |= 0x04)
#define RST_LO()  (PD_ODR &= (uint8_t)~0x04)

static uint8_t spi_xfer(uint8_t b) {
    while (!(SPI_SR & SPI_SR_TXE)) {
    }
    SPI_DR = b;
    while (!(SPI_SR & SPI_SR_RXNE)) {
    }
    return SPI_DR;
}

void cyrf_hw_init(void) {
    /* PE5 = CS (active-LOW, push-pull, idle HIGH) */
    PE_ODR |= 0x20;
    PE_CR1 |= 0x20;
    PE_DDR |= 0x20;

    /* PC5=SCK (out), PC6=MOSI (out), PC7=MISO (in pull-up). Leave PC4 untouched! */
    PC_ODR &= (uint8_t)~0x60;
    PC_CR1 |= 0xE0;
    PC_DDR = (uint8_t)((PC_DDR & ~0x80) | 0x60);

    /* SPI master, mode 0, fMASTER/8 = 2 MHz (CYRF6936 max is 4 MHz), SSM+SSI, SPE */
    SPI_CR2 = 0x03;
    SPI_CR1 = 0x54;

    /* Hold CYRF6936 in reset until enabled by RF mode */
    RST_HI();
}

void cyrf_power_down_rst(void) {
    CS_HIGH();
    RST_HI();
}

void cyrf_write_reg(uint8_t addr, uint8_t data) {
    CS_LOW();
    (void)spi_xfer((uint8_t)(0x80 | addr));
    (void)spi_xfer(data);
    CS_HIGH();
}

uint8_t cyrf_read_reg(uint8_t addr) {
    uint8_t v;
    CS_LOW();
    (void)spi_xfer((uint8_t)(addr & 0x7F));
    v = spi_xfer(0x00);
    CS_HIGH();
    return v;
}

void cyrf_write_multi(uint8_t addr, const uint8_t *data, uint8_t len) {
    uint8_t i;
    CS_LOW();
    (void)spi_xfer((uint8_t)(0x80 | addr));
    for (i = 0; i < len; i++) {
        (void)spi_xfer(data[i]);
    }
    CS_HIGH();
}

void cyrf_read_multi(uint8_t addr, uint8_t *data, uint8_t len) {
    uint8_t i;
    CS_LOW();
    (void)spi_xfer((uint8_t)(addr & 0x7F));
    for (i = 0; i < len; i++) {
        data[i] = spi_xfer(0x00);
    }
    CS_HIGH();
}

uint8_t cyrf_reset(void) {
    RST_HI();
    delay_us(150);
    RST_LO();
    delay_us(200);

    cyrf_write_reg(CYRF_1D_MODE_OVERRIDE, 0x01); /* soft reset */
    delay_us(250);

    cyrf_write_reg(CYRF_0C_XTAL_CTRL, 0xC0);     /* XOUT as GPIO */
    cyrf_write_reg(CYRF_0D_IO_CFG, 0x04);        /* PACTL as GPIO */
    cyrf_set_txrx_mode(CYRF_TXRX_OFF);

    return (cyrf_read_reg(CYRF_10_FRAMING_CFG) == 0xA5) ? 1 : 0;
}

void cyrf_set_txrx_mode(uint8_t mode) {
    if (mode == CYRF_TXRX_OFF) {
        cyrf_write_reg(CYRF_0F_XACT_CFG, 0x24); /* IDLE */
        cyrf_write_reg(CYRF_0E_GPIO_CTRL, 0x00);
    } else if (mode == CYRF_TX_EN) {
        cyrf_write_reg(CYRF_0F_XACT_CFG, 0x28); /* TX end state */
        cyrf_write_reg(CYRF_0E_GPIO_CTRL, 0x80);
    } else {
        cyrf_write_reg(CYRF_0F_XACT_CFG, 0x2C); /* RX end state */
        cyrf_write_reg(CYRF_0E_GPIO_CTRL, 0x20);
    }
}

void cyrf_set_channel(uint8_t ch) {
    cyrf_write_reg(CYRF_00_CHANNEL, ch);
}

void cyrf_set_crc_seed(uint8_t lsb, uint8_t msb) {
    cyrf_write_reg(CYRF_15_CRC_SEED_LSB, lsb);
    cyrf_write_reg(CYRF_16_CRC_SEED_MSB, msb);
}

void cyrf_set_sop_index(uint8_t idx) {
    cyrf_write_multi(CYRF_22_SOP_CODE, g_sop_codes[idx % 20], 8);
}

void cyrf_set_power(uint8_t cfg_bits, uint8_t pwr) {
    cyrf_write_reg(CYRF_03_TX_CFG, (uint8_t)(cfg_bits | (pwr & 0x07)));
}

void cyrf_write_packet_len(const uint8_t *buf, uint8_t len) {
    cyrf_write_reg(CYRF_01_TX_LENGTH, len);
    cyrf_write_reg(CYRF_02_TX_CTRL, 0x43);
    cyrf_write_multi(CYRF_20_TX_BUFFER, buf, len);
    cyrf_write_reg(CYRF_02_TX_CTRL, 0x83);
}

void cyrf_read_packet_len(uint8_t *buf, uint8_t len) {
    cyrf_read_multi(CYRF_21_RX_BUFFER, buf, len);
}

void cyrf_abort_rx(void) {
    cyrf_write_reg(CYRF_29_RX_ABORT, 0x20);
    cyrf_write_reg(CYRF_0F_XACT_CFG, 0x24);
    cyrf_write_reg(CYRF_29_RX_ABORT, 0x00);
}

void cyrf_read_mfg_id_hw(uint8_t id[6]) {
    cyrf_write_reg(CYRF_25_MFG_ID, 0xFF); /* fuse power ON */
    cyrf_read_multi(CYRF_25_MFG_ID, id, 6);
    cyrf_write_reg(CYRF_25_MFG_ID, 0x00); /* fuse power OFF */
}

uint8_t cyrf_find_best_channel(uint8_t min_ch, uint8_t max_ch) {
    uint8_t best_ch = min_ch;
    uint8_t best_rssi = 0xFF;
    uint8_t ch, rssi;

    if (min_ch < 4) min_ch = 4;
    if (max_ch > 79) max_ch = 79;

    cyrf_set_crc_seed(0x00, 0x00);
    cyrf_set_txrx_mode(CYRF_RX_EN);
    delay_us(1000);

    for (ch = min_ch; ch < max_ch; ch++) {
        cyrf_set_channel(ch);
        delay_us(270);
        if (!(cyrf_read_reg(CYRF_05_RX_CTRL) & 0x80)) {
            cyrf_write_reg(CYRF_05_RX_CTRL, 0x80);
            delay_us(15);
            (void)cyrf_read_reg(CYRF_13_RSSI); /* dummy read */
            delay_us(15);
        }
        rssi = (uint8_t)(cyrf_read_reg(CYRF_13_RSSI) & 0x1F);
        if (rssi < best_rssi) {
            best_rssi = rssi;
            best_ch = ch;
        }
    }

    cyrf_abort_rx();
    cyrf_set_txrx_mode(CYRF_TX_EN);
    return best_ch;
}
