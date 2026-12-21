/* Tactil GT911 por I2C por software (PB6 SCL, PB7 SDA, open drain con pull-ups de 4k7), RST PB4, INT PB5.
 * Direccion 0x5D (INT bajo durante el reset); si no responde se prueba 0x14. */
#include "board.h"
#include "touch.h"

#define SCL(v) pin_set(GPIOB, 6, v)
#define SDA(v) pin_set(GPIOB, 7, v)
#define SDA_IN pin_get(GPIOB, 7)
static uint8_t addr;

static void dly(void) { delay_us(3); }
static void start(void) { SDA(1); SCL(1); dly(); SDA(0); dly(); SCL(0); dly(); }
static void stop(void) { SDA(0); dly(); SCL(1); dly(); SDA(1); dly(); }
static int wr(uint8_t b)
{
    for (int i = 7; i >= 0; i--) { SDA((b >> i) & 1); dly(); SCL(1); dly(); SCL(0); }
    SDA(1); dly(); SCL(1); dly();
    int ack = !SDA_IN;
    SCL(0); dly();
    return ack;
}
static uint8_t rd(int ack)
{
    uint8_t b = 0;
    SDA(1);
    for (int i = 0; i < 8; i++) { dly(); SCL(1); dly(); b = (b << 1) | SDA_IN; SCL(0); }
    SDA(ack ? 0 : 1); dly(); SCL(1); dly(); SCL(0); SDA(1);
    return b;
}
static bool reg_read(uint8_t a, uint16_t reg, uint8_t *buf, int n)
{
    start();
    if (!wr(a << 1) || !wr(reg >> 8) || !wr(reg)) { stop(); return false; }
    start();
    if (!wr((a << 1) | 1)) { stop(); return false; }
    for (int i = 0; i < n; i++) buf[i] = rd(i < n - 1);
    stop();
    return true;
}
static bool reg_write1(uint16_t reg, uint8_t v)
{
    start();
    bool ok = wr(addr << 1) && wr(reg >> 8) && wr(reg) && wr(v);
    stop();
    return ok;
}

bool touch_init(void)
{
    pin_od(GPIOB, 6); pin_od(GPIOB, 7);
    SCL(1); SDA(1);
    pin_mode(GPIOB, 6, PIN_OUT); pin_mode(GPIOB, 7, PIN_OUT);
    pin_mode(GPIOB, 4, PIN_OUT); pin_mode(GPIOB, 5, PIN_OUT);
    pin_set(GPIOB, 4, 0); pin_set(GPIOB, 5, 0); delay_ms(20);
    pin_set(GPIOB, 4, 1); delay_ms(10);
    pin_mode(GPIOB, 5, PIN_IN); delay_ms(60);
    uint8_t id[4];
    if (reg_read(0x5D, 0x8140, id, 4)) addr = 0x5D;
    else if (reg_read(0x14, 0x8140, id, 4)) addr = 0x14;
    return addr != 0;
}

/* lee el ultimo estado: true si hay dedo (x, y en pixeles de la pantalla) */
bool touch_read(int16_t *x, int16_t *y)
{
    static bool down;
    static int16_t lx, ly;
    uint8_t st;
    if (addr && reg_read(addr, 0x814E, &st, 1) && (st & 0x80)) {
        down = false;
        if ((st & 0x0F) > 0) {
            uint8_t p[4];
            if (reg_read(addr, 0x8150, p, 4)) {
                lx = p[0] | (p[1] << 8);
                ly = p[2] | (p[3] << 8);
                down = true;
            }
        }
        reg_write1(0x814E, 0);
    }
    *x = lx; *y = ly;
    return down;
}
