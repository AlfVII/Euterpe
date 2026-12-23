/* Euterpe - bateria y cargador. VBAT_SENSE = VBAT/2 en PA1 (ADC1 canal 1), CHG_N del BQ24075 en PB1 (bajo =
 * cargando), PGOOD_N en PB13 (bajo = hay entrada USB valida), VBUS_SENSE en PA9. */
#include "power.h"
#include "board.h"

#define ADC1_SR    REG(0x40012000)
#define ADC1_CR2   REG(0x40012008)
#define ADC1_SMPR2 REG(0x40012010)
#define ADC1_SQR3  REG(0x40012034)
#define ADC1_DR    REG(0x4001204C)
#define ADC_CCR    REG(0x40012304)

static uint32_t mv_filt;                               /* media movil x16 */

void power_init(void)
{
    RCC_APB2ENR |= 1u << 8;                            /* ADC1 */
    pin_mode(GPIOA, 1, PIN_ANALOG);
    pin_pull(GPIOB, 1, PULL_UP);                       /* CHG_SENSE (CHG_N por 10k) */
    pin_pull(GPIOB, 13, PULL_UP);                      /* PGOOD_SENSE */
    ADC_CCR = 1u << 16;                                /* reloj APB2/4 */
    ADC1_SMPR2 = 7u << 3;                              /* canal 1: 480 ciclos (divisor de 100k) */
    ADC1_SQR3 = 1;
    ADC1_CR2 = 1;                                      /* ADON */
    delay_us(10);
    mv_filt = 0;
}

static uint32_t read_mv(void)
{
    uint32_t acc = 0;
    for (int i = 0; i < 16; i++) {
        ADC1_CR2 |= 1u << 30;                          /* SWSTART */
        while (!(ADC1_SR & 2)) {}
        acc += ADC1_DR & 0xFFF;
    }
    return acc / 16 * 2 * 3300 / 4095;                 /* referencia = 3,3 V del TPS63031 */
}

uint32_t power_vbat_mv(void)
{
    uint32_t mv = read_mv();
    mv_filt = mv_filt ? (mv_filt * 7 + mv) / 8 : mv;
    return mv_filt;
}

bool power_charging(void) { return !pin_get(GPIOB, 1); }
bool power_usb(void) { return pin_get(GPIOA, 9) || !pin_get(GPIOB, 13); }

/* curva de descarga tipica de una LiPo con poca carga (mV -> %) */
uint8_t power_percent(uint32_t mv)
{
    static const uint16_t v[] = { 3300, 3500, 3600, 3700, 3750, 3800, 3900, 4000, 4100, 4180 };
    static const uint8_t p[] = { 0, 5, 10, 30, 45, 55, 70, 82, 93, 100 };
    if (mv <= v[0]) return 0;
    for (int i = 1; i < 10; i++)
        if (mv < v[i]) return p[i - 1] + (p[i] - p[i - 1]) * (mv - v[i - 1]) / (v[i] - v[i - 1]);
    return 100;
}
