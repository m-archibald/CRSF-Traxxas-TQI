#ifndef TRAXXAS_RF_H
#define TRAXXAS_RF_H

#include <stdint.h>

#define RF_MODE_SCAN_ONLY  0
#define RF_MODE_TRX_TQ2    1
#define RF_MODE_TRX_TQ1    2
#define RF_MODE_TRX_TQI    3 /* experimental — from Multi-Module capture notes */

/* Initializes SPI/TIM2/EEPROM cache; leaves CYRF6936 held in reset until mode != 0. */
void    traxxas_rf_init(void);

/* Switches RF mode & RX_Num (0..15). Returns 1 if CYRF6936 responded (or mode==0). */
uint8_t traxxas_rf_set_mode(uint8_t mode, uint8_t rx_num);

/* Starts or cancels native RX bind mode for the current RF mode. */
void    traxxas_rf_set_bind(uint8_t enable);

/* Non-blocking microsecond state machine; pass 6 normalized channels (-1000..+1000). */
void    traxxas_rf_poll(const int16_t ch_norm[6]);

uint8_t traxxas_rf_is_binding(void);
uint8_t traxxas_rf_is_cyrf_ok(void);
uint8_t traxxas_rf_get_mode(void);

#endif /* TRAXXAS_RF_H */
