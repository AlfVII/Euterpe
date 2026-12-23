#pragma once
#include <stdint.h>
#include <stdbool.h>
void power_init(void);
uint32_t power_vbat_mv(void);          /* filtrada; llamar ~1 vez por segundo */
bool power_charging(void);             /* CHG_N bajo: el BQ24075 esta cargando */
bool power_usb(void);                  /* hay USB-C enchufado */
uint8_t power_percent(uint32_t mv);
