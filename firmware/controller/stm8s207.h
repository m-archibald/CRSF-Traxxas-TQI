#ifndef STM8S207_H
#define STM8S207_H

#include <stdint.h>

#define REG8(addr) (*(volatile uint8_t *)(addr))

/* GPIO ports: ODR=+0, IDR=+1, DDR=+2, CR1=+3, CR2=+4 */
#define PA_ODR  REG8(0x5000)
#define PA_IDR  REG8(0x5001)
#define PA_DDR  REG8(0x5002)
#define PA_CR1  REG8(0x5003)
#define PA_CR2  REG8(0x5004)

#define PB_ODR  REG8(0x5005)
#define PB_IDR  REG8(0x5006)
#define PB_DDR  REG8(0x5007)
#define PB_CR1  REG8(0x5008)
#define PB_CR2  REG8(0x5009)

#define PC_ODR  REG8(0x500A)
#define PC_IDR  REG8(0x500B)
#define PC_DDR  REG8(0x500C)
#define PC_CR1  REG8(0x500D)
#define PC_CR2  REG8(0x500E)

#define PD_ODR  REG8(0x500F)
#define PD_IDR  REG8(0x5010)
#define PD_DDR  REG8(0x5011)
#define PD_CR1  REG8(0x5012)
#define PD_CR2  REG8(0x5013)

#define PE_ODR  REG8(0x5014)
#define PE_IDR  REG8(0x5015)
#define PE_DDR  REG8(0x5016)
#define PE_CR1  REG8(0x5017)
#define PE_CR2  REG8(0x5018)

#define PG_ODR  REG8(0x501E)
#define PG_IDR  REG8(0x501F)
#define PG_DDR  REG8(0x5020)
#define PG_CR1  REG8(0x5021)
#define PG_CR2  REG8(0x5022)

/* Flash / Option Bytes */
#define FLASH_CR2   REG8(0x505B)
#define FLASH_NCR2  REG8(0x505C)
#define FLASH_IAPSR REG8(0x505F)
#define FLASH_DUKR  REG8(0x5064)

#define FLASH_CR2_OPT      0x80
#define FLASH_NCR2_NOPT    0x7F
#define FLASH_IAPSR_DUL    0x08
#define FLASH_IAPSR_EOP    0x04

#define OPTBL_ADDR   0x487E
#define OPTBL_NADDR  0x487F
#define UID_ADDR     0x48CD

/* Reset Status */
#define RST_SR      REG8(0x50B3)

/* Clock */
#define CLK_CKDIVR  REG8(0x50C6)
#define CLK_PCKENR1 REG8(0x50C7)
#define CLK_PCKENR2 REG8(0x50CA)

/* Window Watchdog (used for clean software reset) */
#define WWDG_CR     REG8(0x50D1)
#define WWDG_CR_WDGA 0x80

/* Data EEPROM (1.5 KB on STM8S207S8) */
#define EEPROM_BASE 0x4000

/* SPI (0x5200..0x5204; PC5=SCK, PC6=MOSI, PC7=MISO) */
#define SPI_CR1     REG8(0x5200)
#define SPI_CR2     REG8(0x5201)
#define SPI_SR      REG8(0x5203)
#define SPI_DR      REG8(0x5204)

#define SPI_SR_RXNE 0x01
#define SPI_SR_TXE  0x02
#define SPI_SR_BSY  0x80

/* TIM2 (16-bit general-purpose timer; verified on STM8S207S8T6C silicon) */
#define TIM2_CR1    REG8(0x5300)
#define TIM2_EGR    REG8(0x5304)
#define TIM2_CNTRH  REG8(0x530A)
#define TIM2_CNTRL  REG8(0x530B)
#define TIM2_PSCR   REG8(0x530C)
#define TIM2_ARRH   REG8(0x530D)
#define TIM2_ARRL   REG8(0x530E)

#define TIM2_CR1_CEN 0x01

/* UART3 (LINUART on STM8S207, PD5=TX, PD6=RX) */
#define UART3_SR    REG8(0x5240)
#define UART3_DR    REG8(0x5241)
#define UART3_BRR1  REG8(0x5242)
#define UART3_BRR2  REG8(0x5243)
#define UART3_CR1   REG8(0x5244)
#define UART3_CR2   REG8(0x5245)

#define UART3_SR_TXE  0x80
#define UART3_SR_TC   0x40
#define UART3_SR_RXNE 0x20
#define UART3_SR_OR   0x08
#define UART3_SR_FE   0x02

#define UART3_CR2_RIEN 0x20
#define UART3_CR2_TEN  0x08
#define UART3_CR2_REN  0x04

/* TIM4 (8-bit basic timer) */
#define TIM4_CR1    REG8(0x5340)
#define TIM4_IER    REG8(0x5341)
#define TIM4_SR     REG8(0x5342)
#define TIM4_EGR    REG8(0x5343)
#define TIM4_CNTR   REG8(0x5344)
#define TIM4_PSCR   REG8(0x5345)
#define TIM4_ARR    REG8(0x5346)

#define TIM4_CR1_CEN 0x01
#define TIM4_SR_UIF  0x01

/* ADC2 (10-bit SAR on STM8S207) */
#define ADC2_CSR    REG8(0x5400)
#define ADC2_CR1    REG8(0x5401)
#define ADC2_CR2    REG8(0x5402)
#define ADC2_DRH    REG8(0x5404)
#define ADC2_DRL    REG8(0x5405)

#define ADC2_CSR_EOC  0x80
#define ADC2_CR1_ADON 0x01
#define ADC2_CR2_ALIGN 0x08

#endif /* STM8S207_H */
