/* Euterpe - firmware de prueba de la placa (bare metal, sin bibliotecas).
 * Comprueba: cristal HSE 12 MHz, pantalla ST7789V (SPI1, lee su ID), tactil GT911 (I2C por software),
 * botones, VBUS / cargador y tension de bateria. Pinta los resultados en la pantalla y los guarda en
 * flash (sector 7, 0x08060000) para leerlos despues por DFU:
 *   dfu-util -a 0 -d 0483:df11 -s 0x08060000:256 -U informe.bin
 * Pines (parts.py): LCD CS PA4, SCK PA5, MISO PA6, MOSI PA7, DC PC4, RST PC5, luz PA8 (Q1);
 * tactil SCL PB6, SDA PB7, RST PB4, INT PB5; PWR_HOLD PC2; VOL+ PC3, VOL- PC6, BTN_SENSE PA0;
 * VBUS_SENSE PA9, CHG_SENSE PB1, PGOOD_SENSE PB13, VBAT_SENSE PA1 (VBAT/2). */
#include <stdint.h>

void usb_init(void);
void enter_bootloader(void);
void bootloader_check(void);
void OTG_FS_IRQHandler(void);
void USART2_IRQHandler(void);
void usb_bridge_start(void);
uint32_t usb_pclk1;                                   /* para usb_dfu_rt.c (baudrate del puente) */

#define REG(a) (*(volatile uint32_t *)(a))
/* RCC */
#define RCC_CR      REG(0x40023800)
#define RCC_PLLCFGR REG(0x40023804)
#define RCC_CFGR    REG(0x40023808)
#define RCC_AHB1ENR REG(0x40023830)
#define RCC_APB1ENR REG(0x40023840)
#define RCC_APB2ENR REG(0x40023844)
/* FLASH / PWR */
#define FLASH_ACR   REG(0x40023C00)
#define FLASH_KEYR  REG(0x40023C04)
#define FLASH_SR    REG(0x40023C0C)
#define FLASH_CR    REG(0x40023C10)
#define PWR_CR      REG(0x40007000)
/* GPIO */
#define GPIOA 0x40020000u
#define GPIOB 0x40020400u
#define GPIOC 0x40020800u
#define MODER(p)   REG((p) + 0x00)
#define OTYPER(p)  REG((p) + 0x04)
#define OSPEEDR(p) REG((p) + 0x08)
#define PUPDR(p)   REG((p) + 0x0C)
#define IDR(p)     REG((p) + 0x10)
#define BSRR(p)    REG((p) + 0x18)
#define AFRL(p)    REG((p) + 0x20)
/* SPI1 */
#define SPI1_CR1 REG(0x40013000)
#define SPI1_SR  REG(0x40013008)
#define SPI1_DR  REG(0x4001300C)
/* ADC1 */
#define ADC1_SR    REG(0x40012000)
#define ADC1_CR2   REG(0x40012008)
#define ADC1_SMPR2 REG(0x40012010)
#define ADC1_SQR3  REG(0x40012034)
#define ADC1_DR    REG(0x4001204C)
#define ADC_CCR    REG(0x40012304)
/* nucleo */
#define SYST_CSR  REG(0xE000E010)
#define SYST_RVR  REG(0xE000E014)
#define SYST_CVR  REG(0xE000E018)
#define DEMCR     REG(0xE000EDFC)
#define DWT_CTRL  REG(0xE0001000)
#define DWT_CYCCNT REG(0xE0001004)

#define REPORT_ADDR 0x08060000u

static volatile uint32_t ms;
static uint32_t sysclk = 16000000;

void SysTick_Handler(void) { ms++; }

static void delay_ms(uint32_t d) { uint32_t t = ms; while (ms - t < d) {} }
static void delay_us(uint32_t d) { uint32_t t = DWT_CYCCNT, n = d * (sysclk / 1000000); while (DWT_CYCCNT - t < n) {} }

static void pin_set(uint32_t port, int pin, int v) { BSRR(port) = v ? (1u << pin) : (1u << (pin + 16)); }
static int pin_get(uint32_t port, int pin) { return (IDR(port) >> pin) & 1; }
static void pin_mode(uint32_t port, int pin, int mode) { MODER(port) = (MODER(port) & ~(3u << (2 * pin))) | ((uint32_t)mode << (2 * pin)); }
static void pin_pull(uint32_t port, int pin, int pull) { PUPDR(port) = (PUPDR(port) & ~(3u << (2 * pin))) | ((uint32_t)pull << (2 * pin)); }
enum { IN = 0, OUT = 1, AF = 2, ANALOG = 3 };
enum { NOPULL = 0, PULLUP = 1 };

/* ------------------------------------------------------------------ informe (se guarda en flash) */
typedef struct {
    uint32_t magic;          /* 'EUT1' */
    uint32_t hse_ok;         /* 1 = arranco el cristal de 12 MHz y el PLL a 96 MHz */
    uint32_t sysclk;
    uint32_t lcd_id;         /* ST7789V esperado 0x858552 */
    uint32_t tp_addr;        /* 0x5D / 0x14, 0 = no responde */
    uint8_t  tp_pid[4];      /* "911" */
    uint32_t tp_cfg_ver;
    uint32_t tp_xres, tp_yres;
    uint32_t touches;        /* lecturas con dedo */
    uint32_t touch_x, touch_y;
    uint32_t tp_i2c_err;
    uint32_t pins;           /* bit0 VBUS, bit1 CHG (0=cargando), bit2 PGOOD (0=USB ok), bit3 BTN, bit4 VOL+, bit5 VOL- (1=pulsado) */
    uint32_t vbat_mv;
    uint32_t n_volup, n_voldn, n_btn;
    uint32_t uptime_ms;
    uint32_t saves;
    uint32_t lse_ms;         /* ms que tardo en arrancar el cristal de 32,768 kHz, 0 = no arranco */
    uint32_t esp_state;      /* 0 no probado, 1 mudo, 2 habla pero no responde a SYNC, 3 SYNC ok, 4 SYNC + MAC ok */
    uint32_t esp_rom_bytes;  /* bytes que imprime la ROM del ESP32 al arrancar en modo descarga */
    uint32_t esp_mac_hi, esp_mac_lo;
    uint32_t esp_boot_bytes; /* bytes que imprime al arrancar normal */
    uint32_t sd_stage;       /* 100 = todo bien; si no, paso donde fallo (ver informe.py) */
    uint32_t sd_mb;
    uint32_t sd_mid;
    uint8_t  sd_pnm[8];
    uint32_t sd_sig;         /* bytes 510-511 del bloque 0 (0xAA55 = MBR/particion) */
    uint32_t sd_hc;          /* 1 = SDHC/SDXC */
} report_t;
static report_t R;

static void flash_wait(void) { while (FLASH_SR & (1u << 16)) {} }
static void save_report(void)
{
    R.uptime_ms = ms; R.saves++;
    FLASH_KEYR = 0x45670123; FLASH_KEYR = 0xCDEF89AB;
    flash_wait();
    FLASH_SR = 0xF3;                                   /* borrar errores anteriores */
    FLASH_CR = (1u << 1) | (7u << 3) | (2u << 8);      /* SER, sector 7, x32 */
    FLASH_CR |= 1u << 16;                              /* STRT */
    flash_wait();
    FLASH_CR = (1u << 0) | (2u << 8);                  /* PG, x32 */
    const uint32_t *s = (const uint32_t *)&R;
    for (unsigned i = 0; i < sizeof R / 4; i++) {
        REG(REPORT_ADDR + 4 * i) = s[i];
        flash_wait();
    }
    FLASH_CR = 1u << 31;                               /* LOCK */
}

/* ------------------------------------------------------------------ reloj */
static int clock_init(void)
{
    RCC_CR |= 1u << 16;                                /* HSEON */
    for (uint32_t i = 0; i < 2000000; i++)
        if (RCC_CR & (1u << 17)) goto hse_ready;
    RCC_CR &= ~(1u << 16);
    return 0;                                          /* se queda en HSI 16 MHz y lo dice en pantalla */
hse_ready:
    RCC_APB1ENR |= 1u << 28;                           /* PWREN */
    PWR_CR |= 3u << 14;                                /* VOS escala 1 */
    FLASH_ACR = 3 | (1u << 8) | (1u << 9) | (1u << 10);/* 3 WS, prefetch, caches */
    /* 12 MHz /M12 = 1 MHz, xN192 = 192 MHz, /P2 = 96 MHz, /Q4 = 48 MHz (USB), R = 2 */
    RCC_PLLCFGR = 12 | (192u << 6) | (0u << 16) | (1u << 22) | (4u << 24) | (2u << 28);
    RCC_CR |= 1u << 24;
    while (!(RCC_CR & (1u << 25))) {}
    RCC_CFGR = (4u << 10) | 2;                         /* APB1 /2 (48 MHz), APB2 /1, SYSCLK = PLL */
    while (((RCC_CFGR >> 2) & 3) != 2) {}
    sysclk = 96000000;
    return 1;
}

/* ------------------------------------------------------------------ pantalla ST7789V */
#define LCD_W 240
#define LCD_H 320
static void spi_speed(int br) { SPI1_CR1 = (SPI1_CR1 & ~(1u << 6)) & ~(7u << 3); SPI1_CR1 |= ((uint32_t)br << 3) | (1u << 6); }
static uint8_t spi_xfer(uint8_t b)
{
    while (!(SPI1_SR & 2)) {}
    SPI1_DR = b;
    while (!(SPI1_SR & 1)) {}
    return (uint8_t)SPI1_DR;
}
static void spi_tx(uint8_t b) { while (!(SPI1_SR & 2)) {} *(volatile uint8_t *)&SPI1_DR = b; }
static void spi_flush(void) { while (!(SPI1_SR & 2)) {} while (SPI1_SR & (1u << 7)) {} (void)SPI1_DR; (void)SPI1_SR; }

#define CS(v)  pin_set(GPIOA, 4, v)
#define DC(v)  pin_set(GPIOC, 4, v)
static void lcd_cmd(uint8_t c) { spi_flush(); DC(0); CS(0); spi_tx(c); spi_flush(); DC(1); }
static void lcd_data(uint8_t d) { spi_tx(d); }
static void lcd_end(void) { spi_flush(); CS(1); }

static uint32_t lcd_read_id(void)
{
    spi_speed(7);                                      /* lectura lenta (/256) */
    spi_flush(); DC(0); CS(0); spi_xfer(0x04); DC(1);
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = (v << 8) | spi_xfer(0x00);
    CS(1);
    spi_speed(1);                                      /* escritura /4 */
    return (v >> 7) & 0xFFFFFF;                        /* 1 bit de reloj ficticio antes de los 24 bits */
}

static void lcd_init(void)
{
    pin_set(GPIOC, 5, 1); delay_ms(5);
    pin_set(GPIOC, 5, 0); delay_ms(20);
    pin_set(GPIOC, 5, 1); delay_ms(150);
    lcd_cmd(0x01); lcd_end(); delay_ms(150);           /* SWRESET */
    lcd_cmd(0x11); lcd_end(); delay_ms(120);           /* SLPOUT */
    lcd_cmd(0x3A); lcd_data(0x55); lcd_end();          /* 16 bit/pixel */
    lcd_cmd(0x36); lcd_data(0x00); lcd_end();          /* MADCTL: vertical, RGB */
    lcd_cmd(0x21); lcd_end();                          /* INVON (paneles IPS) */
    lcd_cmd(0x13); lcd_end();                          /* NORON */
    lcd_cmd(0x29); lcd_end(); delay_ms(20);            /* DISPON */
}

static void lcd_window(int x0, int y0, int x1, int y1)
{
    lcd_cmd(0x2A); lcd_data(x0 >> 8); lcd_data(x0); lcd_data(x1 >> 8); lcd_data(x1);
    lcd_cmd(0x2B); lcd_data(y0 >> 8); lcd_data(y0); lcd_data(y1 >> 8); lcd_data(y1);
    lcd_cmd(0x2C);
}
static void lcd_fill(int x, int y, int w, int h, uint16_t c)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > LCD_W) w = LCD_W - x;
    if (y + h > LCD_H) h = LCD_H - y;
    if (w <= 0 || h <= 0) return;
    lcd_window(x, y, x + w - 1, y + h - 1);
    for (int32_t n = (int32_t)w * h; n > 0; n--) { lcd_data(c >> 8); lcd_data(c); }
    lcd_end();
}

#define RGB(r, g, b) (uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3))
#define BLACK RGB(0, 0, 0)
#define WHITE RGB(255, 255, 255)
#define RED   RGB(255, 0, 0)
#define GREEN RGB(0, 255, 0)
#define BLUE  RGB(0, 0, 255)
#define GREY  RGB(90, 90, 90)
#define YELLOW RGB(255, 220, 0)
#define MINT  RGB(80, 230, 170)
#define PINK  RGB(255, 60, 170)

/* fuente 5x7, ASCII 0x20-0x5A (minusculas se pintan en mayusculas) */
static const uint8_t font[][5] = {
 {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
 {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x56,0x20,0x50},{0x00,0x08,0x07,0x03,0x00},
 {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x2A,0x1C,0x7F,0x1C,0x2A},{0x08,0x08,0x3E,0x08,0x08},
 {0x00,0x80,0x70,0x30,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x00,0x60,0x60,0x00},{0x20,0x10,0x08,0x04,0x02},
 {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x72,0x49,0x49,0x49,0x46},{0x21,0x41,0x49,0x4D,0x33},
 {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x31},{0x41,0x21,0x11,0x09,0x07},
 {0x36,0x49,0x49,0x49,0x36},{0x46,0x49,0x49,0x29,0x1E},{0x00,0x00,0x14,0x00,0x00},{0x00,0x40,0x34,0x00,0x00},
 {0x00,0x08,0x14,0x22,0x41},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x59,0x09,0x06},
 {0x3E,0x41,0x5D,0x59,0x4E},{0x7C,0x12,0x11,0x12,0x7C},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
 {0x7F,0x41,0x41,0x41,0x3E},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x41,0x51,0x73},
 {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
 {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x1C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
 {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x26,0x49,0x49,0x49,0x32},
 {0x03,0x01,0x7F,0x01,0x03},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
 {0x63,0x14,0x08,0x14,0x63},{0x03,0x04,0x78,0x04,0x03},{0x61,0x59,0x49,0x4D,0x43},
};

static void lcd_char(int x, int y, char ch, int s, uint16_t fg, uint16_t bg)
{
    if (ch >= 'a' && ch <= 'z') ch -= 32;
    if (ch < 0x20 || ch > 0x5A) ch = '?';
    const uint8_t *g = font[ch - 0x20];
    if (x + 6 * s > LCD_W || y + 8 * s > LCD_H) return;
    lcd_window(x, y, x + 6 * s - 1, y + 8 * s - 1);
    for (int row = 0; row < 8; row++)
        for (int sy = 0; sy < s; sy++)
            for (int col = 0; col < 6; col++) {
                uint16_t c = (col < 5 && (g[col] >> row) & 1) ? fg : bg;
                for (int sx = 0; sx < s; sx++) { lcd_data(c >> 8); lcd_data(c); }
            }
    lcd_end();
}
static void lcd_text(int x, int y, const char *t, int s, uint16_t fg, uint16_t bg)
{
    for (; *t; t++, x += 6 * s) lcd_char(x, y, *t, s, fg, bg);
}

/* ------------------------------------------------------------------ texto */
static char *put_s(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *put_u(char *p, uint32_t v)
{
    char b[11]; int n = 0;
    do { b[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) *p++ = b[--n];
    *p = 0; return p;
}
static char *put_x(char *p, uint32_t v, int digits)
{
    for (int i = digits - 1; i >= 0; i--) *p++ = "0123456789ABCDEF"[(v >> (4 * i)) & 15];
    *p = 0; return p;
}

/* ------------------------------------------------------------------ I2C por software (PB6 SCL, PB7 SDA, open drain) */
#define SCL(v) pin_set(GPIOB, 6, v)
#define SDA(v) pin_set(GPIOB, 7, v)
#define SDA_IN pin_get(GPIOB, 7)
static void i2c_dly(void) { delay_us(5); }
static void i2c_start(void) { SDA(1); SCL(1); i2c_dly(); SDA(0); i2c_dly(); SCL(0); i2c_dly(); }
static void i2c_stop(void) { SDA(0); i2c_dly(); SCL(1); i2c_dly(); SDA(1); i2c_dly(); }
static int i2c_wr(uint8_t b)
{
    for (int i = 7; i >= 0; i--) { SDA((b >> i) & 1); i2c_dly(); SCL(1); i2c_dly(); SCL(0); }
    SDA(1); i2c_dly(); SCL(1); i2c_dly();
    int ack = !SDA_IN;
    SCL(0); i2c_dly();
    return ack;
}
static uint8_t i2c_rd(int ack)
{
    uint8_t b = 0;
    SDA(1);
    for (int i = 0; i < 8; i++) { i2c_dly(); SCL(1); i2c_dly(); b = (b << 1) | SDA_IN; SCL(0); }
    SDA(ack ? 0 : 1); i2c_dly(); SCL(1); i2c_dly(); SCL(0); SDA(1);
    return b;
}
static int gt_read(uint8_t addr, uint16_t reg, uint8_t *buf, int n)
{
    i2c_start();
    if (!i2c_wr(addr << 1) || !i2c_wr(reg >> 8) || !i2c_wr(reg)) { i2c_stop(); R.tp_i2c_err++; return 0; }
    i2c_start();
    if (!i2c_wr((addr << 1) | 1)) { i2c_stop(); R.tp_i2c_err++; return 0; }
    for (int i = 0; i < n; i++) buf[i] = i2c_rd(i < n - 1);
    i2c_stop();
    return 1;
}
static int gt_write1(uint8_t addr, uint16_t reg, uint8_t v)
{
    i2c_start();
    int ok = i2c_wr(addr << 1) && i2c_wr(reg >> 8) && i2c_wr(reg) && i2c_wr(v);
    i2c_stop();
    if (!ok) R.tp_i2c_err++;
    return ok;
}

static void touch_init(void)
{
    /* reset GT911 con INT bajo -> direccion 0x5D */
    pin_mode(GPIOB, 4, OUT); pin_mode(GPIOB, 5, OUT);
    pin_set(GPIOB, 4, 0); pin_set(GPIOB, 5, 0); delay_ms(20);
    pin_set(GPIOB, 4, 1); delay_ms(10);
    pin_mode(GPIOB, 5, IN); delay_ms(60);
    static const uint8_t addrs[2] = { 0x5D, 0x14 };
    for (int i = 0; i < 2; i++) {
        uint8_t b[4];
        if (gt_read(addrs[i], 0x8140, b, 4)) {
            R.tp_addr = addrs[i];
            for (int k = 0; k < 4; k++) R.tp_pid[k] = b[k];
            uint8_t c[5];
            if (gt_read(addrs[i], 0x8047, c, 5)) {
                R.tp_cfg_ver = c[0];
                R.tp_xres = c[1] | (c[2] << 8);
                R.tp_yres = c[3] | (c[4] << 8);
            }
            return;
        }
    }
}

/* ------------------------------------------------------------------ ADC (VBAT/2 en PA1) */
static uint32_t vbat_mv(void)
{
    uint32_t acc = 0;
    for (int i = 0; i < 16; i++) {
        ADC1_CR2 |= 1u << 30;                          /* SWSTART */
        while (!(ADC1_SR & 2)) {}
        acc += ADC1_DR & 0xFFF;
    }
    return acc / 16 * 2 * 3300 / 4095;                 /* referencia = 3,3 V nominal */
}


/* ------------------------------------------------------------------ cristal de 32,768 kHz (LSE) */
#define RCC_BDCR REG(0x40023870)
static uint32_t lse_test(void)
{
    RCC_APB1ENR |= 1u << 28;
    PWR_CR |= 1u << 8;                                 /* DBP: acceso al dominio de respaldo */
    RCC_BDCR |= 1;                                     /* LSEON */
    uint32_t t = ms;
    while (ms - t < 3000)
        if (RCC_BDCR & 2) return (ms - t) ? (ms - t) : 1;
    return 0;
}

/* ------------------------------------------------------------------ ESP32 por USART2 (PA2 -> RXD0, PA3 <- TXD0) */
#define U2_SR  REG(0x40004400)
#define U2_DR  REG(0x40004404)
#define U2_BRR REG(0x40004408)
#define U2_CR1 REG(0x4000440C)
static void u2_init(void)
{
    RCC_APB1ENR |= 1u << 17;
    AFRL(GPIOA) = (AFRL(GPIOA) & ~0xFF00u) | (7u << 8) | (7u << 12);
    pin_pull(GPIOA, 3, PULLUP);
    pin_mode(GPIOA, 2, AF); pin_mode(GPIOA, 3, AF);
    uint32_t pclk1 = R.hse_ok ? sysclk / 2 : sysclk;
    U2_BRR = (pclk1 + 57600) / 115200;
    U2_CR1 = (1u << 13) | (1u << 3) | (1u << 2);
}
static void u2_put(uint8_t b) { while (!(U2_SR & (1u << 7))) {} U2_DR = b; }
static int u2_get(uint32_t timeout)
{
    uint32_t t = ms;
    do {
        uint32_t sr = U2_SR;
        if (sr & (1u << 5)) return (int)(U2_DR & 0xFF);
        if (sr & (1u << 3)) (void)U2_DR;              /* ORE */
    } while (ms - t < timeout);
    return -1;
}
/* lee hasta quiet_ms de silencio o max_ms en total: un ESP32 sin programa repite su error de arranque sin parar */
static uint32_t u2_drain(uint32_t quiet_ms, uint32_t max_ms)
{
    uint32_t n = 0, t = ms;
    while (ms - t < max_ms && u2_get(quiet_ms) >= 0) n++;
    return n;
}
static void slip_put(uint8_t b)
{
    if (b == 0xC0) { u2_put(0xDB); u2_put(0xDC); }
    else if (b == 0xDB) { u2_put(0xDB); u2_put(0xDD); }
    else u2_put(b);
}
static void esp_cmd(uint8_t cmd, const uint8_t *data, uint16_t n)
{
    u2_put(0xC0);
    slip_put(0x00); slip_put(cmd); slip_put(n & 0xFF); slip_put(n >> 8);
    for (int i = 0; i < 4; i++) slip_put(0);          /* checksum: solo cuenta en comandos de datos */
    for (int i = 0; i < n; i++) slip_put(data[i]);
    u2_put(0xC0);
}
/* espera una respuesta SLIP al comando cmd; devuelve 1 y el campo value si el estado es 0 */
static int esp_resp(uint8_t cmd, uint32_t *value, uint32_t timeout)
{
    uint8_t f[32]; int n = -1, esc = 0;
    uint32_t t = ms;
    while (ms - t < timeout) {
        int c = u2_get(5);
        if (c < 0) continue;
        if (c == 0xC0) {
            if (n >= 10 && f[0] == 0x01 && f[1] == cmd) {
                if (value) *value = f[4] | (f[5] << 8) | (f[6] << 16) | ((uint32_t)f[7] << 24);
                return f[8] == 0;
            }
            n = 0; continue;
        }
        if (n < 0) continue;
        if (esc) { c = (c == 0xDC) ? 0xC0 : 0xDB; esc = 0; }
        else if (c == 0xDB) { esc = 1; continue; }
        if (n < (int)sizeof f) f[n++] = (uint8_t)c;
    }
    return 0;
}
static void esp_reset(int download)
{
    pin_set(GPIOC, 1, download ? 0 : 1); pin_mode(GPIOC, 1, OUT);   /* GPIO0 = BOOT */
    pin_set(GPIOC, 0, 0); pin_mode(GPIOC, 0, OUT);                  /* EN */
    delay_ms(50);
    pin_set(GPIOC, 0, 1);
}
static void esp_test(void)
{
    u2_init();
    u2_drain(20, 200);
    esp_reset(1);
    R.esp_rom_bytes = u2_drain(150, 500);                   /* "rst:0x1 ... waiting for download" */
    R.esp_state = R.esp_rom_bytes ? 2 : 1;
    static const uint8_t sync[36] = { 0x07, 0x07, 0x12, 0x20,
        0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,
        0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55 };
    for (int i = 0; i < 10 && R.esp_state < 3; i++) {
        esp_cmd(0x08, sync, sizeof sync);
        if (esp_resp(0x08, 0, 100)) R.esp_state = 3;
    }
    if (R.esp_state == 3) {
        u2_drain(50, 300);                                  /* la ROM contesta varias veces al SYNC */
        uint32_t w0, w1;
        static const uint8_t a0[4] = { 0x04, 0xA0, 0xF5, 0x3F }, a1[4] = { 0x08, 0xA0, 0xF5, 0x3F };
        esp_cmd(0x0A, a0, 4);
        int ok0 = esp_resp(0x0A, &w0, 200);
        esp_cmd(0x0A, a1, 4);
        int ok1 = esp_resp(0x0A, &w1, 200);
        if (ok0 && ok1) {
            R.esp_mac_hi = ((w1 >> 8) & 0xFF) << 8 | (w1 & 0xFF);
            R.esp_mac_lo = w0;
            R.esp_state = 4;
        }
    }
    esp_reset(0);                                      /* arranque normal (BOOT alto) */
    R.esp_boot_bytes = u2_drain(300, 1000);
    pin_mode(GPIOC, 1, IN);                            /* GPIO0 vuelve a su pull-up */
}

/* ------------------------------------------------------------------ microSD por SDIO (PC8-11 D0-D3, PC12 CLK, PD2 CMD) */
#define SD_BASE   0x40012C00u
#define SD_POWER  REG(SD_BASE + 0x00)
#define SD_CLKCR  REG(SD_BASE + 0x04)
#define SD_ARG    REG(SD_BASE + 0x08)
#define SD_CMD    REG(SD_BASE + 0x0C)
#define SD_RESP1  REG(SD_BASE + 0x14)
#define SD_RESP2  REG(SD_BASE + 0x18)
#define SD_RESP3  REG(SD_BASE + 0x1C)
#define SD_DTIMER REG(SD_BASE + 0x24)
#define SD_DLEN   REG(SD_BASE + 0x28)
#define SD_DCTRL  REG(SD_BASE + 0x2C)
#define SD_STA    REG(SD_BASE + 0x34)
#define SD_ICR    REG(SD_BASE + 0x38)
#define SD_FIFO   REG(SD_BASE + 0x80)
#define GPIOD 0x40020C00u
static int sd_cmd(uint8_t idx, uint32_t arg, int resp, int ignore_crc)
{
    SD_ICR = 0x00C007FF;
    SD_ARG = arg;
    SD_CMD = idx | ((uint32_t)resp << 6) | (1u << 10);
    uint32_t t = ms;
    while (ms - t < 100) {
        uint32_t st = SD_STA;
        if (resp == 0) { if (st & (1u << 7)) return 1; continue; }
        if (st & (1u << 6)) return 1;                  /* CMDREND */
        if (st & (1u << 2)) return 0;                  /* CTIMEOUT */
        if (st & (1u << 0)) return ignore_crc;         /* CCRCFAIL (normal en R3) */
    }
    return 0;
}
static int sd_read_block0(uint32_t *buf)
{
    SD_ICR = 0x00C007FF;
    SD_DTIMER = 0x00FFFFFF; SD_DLEN = 512;
    SD_DCTRL = 1 | 2 | (9u << 4);                      /* DTEN, tarjeta -> STM32, bloques de 512 */
    if (!sd_cmd(17, 0, 1, 0)) return 0;
    int n = 0; uint32_t t = ms;
    while (ms - t < 500) {
        uint32_t st = SD_STA;
        if (st & ((1u << 1) | (1u << 3) | (1u << 5))) return 0;   /* DCRCFAIL, DTIMEOUT, RXOVERR */
        if (st & (1u << 21)) { uint32_t w = SD_FIFO; if (n < 128) buf[n++] = w; }
        else if (st & (1u << 8)) break;                /* DATAEND */
    }
    return n == 128;
}
static void sd_test(void)
{
    static uint32_t b1[128], b4[128];
    if (!R.hse_ok) { R.sd_stage = 0; return; }        /* SDIO va con el reloj de 48 MHz del PLL */
    RCC_AHB1ENR |= 1u << 3;                            /* GPIOD */
    RCC_APB2ENR |= 1u << 11;                           /* SDIO */
    REG(GPIOC + 0x24) = (REG(GPIOC + 0x24) & ~0xFFFFFu) | 0xCCCCC;   /* PC8-12 AF12 */
    AFRL(GPIOD) = (AFRL(GPIOD) & ~0xF00u) | (12u << 8);              /* PD2 AF12 */
    for (int i = 8; i <= 12; i++) { pin_mode(GPIOC, i, AF); OSPEEDR(GPIOC) |= 3u << (2 * i); }
    for (int i = 8; i <= 11; i++) pin_pull(GPIOC, i, PULLUP);
    pin_mode(GPIOD, 2, AF); OSPEEDR(GPIOD) |= 3u << 4; pin_pull(GPIOD, 2, PULLUP);
    SD_POWER = 3; delay_ms(5);
    SD_CLKCR = 118 | (1u << 8);                        /* 48 MHz / 120 = 400 kHz */
    delay_ms(5);
    sd_cmd(0, 0, 0, 0);
    int v2 = sd_cmd(8, 0x1AA, 1, 0) && (SD_RESP1 & 0xFFF) == 0x1AA;
    R.sd_stage = 1;
    uint32_t t = ms; int ready = 0, any = 0;
    while (ms - t < 1500) {
        if (!sd_cmd(55, 0, 1, 0)) break;
        if (!sd_cmd(41, 0x00FF8000 | (v2 ? 0x40000000u : 0), 1, 1)) break;
        any = 1;
        if (SD_RESP1 & 0x80000000u) { ready = 1; break; }
        delay_ms(10);
    }
    if (!any) return;                                  /* 1: no hay tarjeta o CMD/CLK no llegan */
    R.sd_stage = 2; if (!ready) return;
    R.sd_hc = (SD_RESP1 >> 30) & 1;
    R.sd_stage = 3; if (!sd_cmd(2, 0, 3, 0)) return;
    uint32_t c1 = SD_RESP1, c2 = SD_RESP2;
    R.sd_mid = c1 >> 24;
    R.sd_pnm[0] = c1 & 0xFF; R.sd_pnm[1] = c2 >> 24; R.sd_pnm[2] = c2 >> 16; R.sd_pnm[3] = c2 >> 8; R.sd_pnm[4] = c2;
    R.sd_stage = 4; if (!sd_cmd(3, 0, 1, 0)) return;
    uint32_t rca = SD_RESP1 & 0xFFFF0000u;
    R.sd_stage = 5; if (!sd_cmd(9, rca, 3, 0)) return;
    uint32_t s2 = SD_RESP2, s3 = SD_RESP3;
    if (R.sd_hc) R.sd_mb = ((((s2 & 0x3F) << 16) | (s3 >> 16)) + 1) / 2;
    else {
        uint32_t s1 = SD_RESP1;
        uint32_t c_size = ((s2 & 0x3FF) << 2) | (s3 >> 30), mult = (s3 >> 15) & 7, bl = (s1 >> 16) & 0xF;
        R.sd_mb = ((c_size + 1) << (mult + 2 + bl)) >> 20;
    }
    R.sd_stage = 6; if (!sd_cmd(7, rca, 1, 0)) return;
    sd_cmd(16, 512, 1, 0);
    R.sd_stage = 7; if (!sd_read_block0(b1)) return;
    R.sd_sig = b1[127] >> 16;
    R.sd_stage = 8;
    if (!sd_cmd(55, rca, 1, 0) || !sd_cmd(6, 2, 1, 0)) return;
    SD_CLKCR = 2 | (1u << 8) | (1u << 11);             /* 4 bits, 48 MHz / 4 = 12 MHz */
    delay_ms(1);
    R.sd_stage = 9; if (!sd_read_block0(b4)) return;
    R.sd_stage = 10;
    for (int i = 0; i < 128; i++) if (b1[i] != b4[i]) return;
    R.sd_stage = 100;
}

static void read_status(int btn, int up, int dn)
{
    R.vbat_mv = vbat_mv();
    int vbus = pin_get(GPIOA, 9), chg = pin_get(GPIOB, 1), pg = pin_get(GPIOB, 13);
    R.pins = vbus | (chg << 1) | (pg << 2) | (btn << 3) | (up << 4) | (dn << 5);
}

/* ------------------------------------------------------------------ pantalla de estado */
#define TXT_S 2
#define LINE(n) (4 + (n) * 18)
static void line(int n, const char *t, uint16_t fg)
{
    lcd_fill(0, LINE(n), LCD_W, 16, BLACK);
    lcd_text(4, LINE(n), t, TXT_S, fg, BLACK);
}

static void color_bars(void)
{
    static const struct { uint16_t c; const char *name; uint16_t fg; } bars[] = {
        { RED, "ROJO", WHITE }, { GREEN, "VERDE", BLACK }, { BLUE, "AZUL", WHITE }, { WHITE, "BLANCO", BLACK }, { BLACK, "NEGRO", WHITE },
    };
    for (unsigned i = 0; i < sizeof bars / sizeof bars[0]; i++) {
        lcd_fill(0, 0, LCD_W, LCD_H, bars[i].c);
        lcd_text(60, 150, bars[i].name, 3, bars[i].fg, bars[i].c);
        delay_ms(700);
    }
    /* franjas: arriba-abajo y pixel de esquina para comprobar orientacion */
    lcd_fill(0, 0, LCD_W, LCD_H, BLACK);
}

int main(void)
{
    RCC_AHB1ENR |= 0x7;                                /* GPIOA, B, C */
    /* mantener la alimentacion encendida (con bateria, al soltar el boton) */
    pin_set(GPIOC, 2, 1); pin_mode(GPIOC, 2, OUT);

    R.magic = 0x31545545;                              /* "EUT1" */
    R.hse_ok = clock_init();
    R.sysclk = sysclk;

    SYST_RVR = sysclk / 1000 - 1; SYST_CVR = 0; SYST_CSR = 7;
    DEMCR |= 1u << 24; DWT_CYCCNT = 0; DWT_CTRL |= 1;

    /* VOL- pulsado al encender = cargador USB-DFU de la ROM (por si este firmware no llega a arrancar el USB) */
    pin_pull(GPIOC, 6, PULLUP);
    delay_ms(5);
    if (!pin_get(GPIOC, 6)) { delay_ms(50); if (!pin_get(GPIOC, 6)) enter_bootloader(); }
    /* USB: interfaz DFU runtime, dfu-util reinicia la placa en el cargador sin tocar BOOT */
    usb_pclk1 = R.hse_ok ? sysclk / 2 : sysclk;
    if (R.hse_ok) usb_init();

    /* entradas */
    pin_pull(GPIOC, 3, PULLUP); pin_pull(GPIOC, 6, PULLUP);       /* VOL+, VOL- */
    pin_pull(GPIOB, 1, PULLUP);                                   /* CHG_SENSE (CHG_N por 10k) */
    pin_mode(GPIOA, 1, ANALOG);
    /* pantalla: PA4 CS, PC4 DC, PC5 RST, PA8 luz; SPI1 AF5 en PA5-7 */
    pin_set(GPIOA, 4, 1); pin_mode(GPIOA, 4, OUT);
    pin_mode(GPIOC, 4, OUT); pin_mode(GPIOC, 5, OUT);
    pin_set(GPIOA, 8, 0); pin_mode(GPIOA, 8, OUT);
    AFRL(GPIOA) = (AFRL(GPIOA) & 0x000FFFFF) | (5u << 20) | (5u << 24) | (5u << 28);
    OSPEEDR(GPIOA) |= (3u << 10) | (3u << 14);
    pin_mode(GPIOA, 5, AF); pin_mode(GPIOA, 6, AF); pin_mode(GPIOA, 7, AF);
    RCC_APB2ENR |= (1u << 12) | (1u << 8);             /* SPI1, ADC1 */
    SPI1_CR1 = (1u << 2) | (1u << 9) | (1u << 8) | (1u << 3) | (1u << 6);   /* master, SSM/SSI, /4, modo 0 */
    /* tactil: I2C por software en open drain (pull-ups de 4k7 en la placa) */
    OTYPER(GPIOB) |= (1u << 6) | (1u << 7);
    SCL(1); SDA(1); pin_mode(GPIOB, 6, OUT); pin_mode(GPIOB, 7, OUT);
    /* ADC1 canal 1, 480 ciclos, reloj APB2/4 */
    ADC_CCR = 1u << 16;
    ADC1_SMPR2 = 7u << 3; ADC1_SQR3 = 1; ADC1_CR2 = 1;

    lcd_init();
    R.lcd_id = lcd_read_id();
    pin_set(GPIOA, 8, 1);                              /* luz de fondo */
    color_bars();
    touch_init();

    char b[48], *p;
    lcd_text(4, LINE(0), "EUTERPE PRUEBA 2", TXT_S, PINK, BLACK);
    line(1, "LSE 32K...", GREY);
    R.lse_ms = lse_test();
    p = put_s(b, R.hse_ok ? "HSE OK" : "HSE FALLA");
    p = put_s(p, R.lse_ms ? " LSE OK" : " LSE FALLA");
    line(1, b, (R.hse_ok && R.lse_ms) ? GREEN : RED);
    p = put_x(put_s(b, "LCD ID "), R.lcd_id, 6); line(2, b, R.lcd_id == 0x858552 ? GREEN : YELLOW);
    if (R.tp_addr) {
        p = put_x(put_s(b, "TACTIL @"), R.tp_addr, 2); p = put_s(p, " ");
        for (int k = 0; k < 4 && R.tp_pid[k] >= 0x20 && R.tp_pid[k] < 0x7F; k++) { p[0] = R.tp_pid[k]; p[1] = 0; p++; }
        line(3, b, GREEN);
        p = put_u(put_s(b, "RES "), R.tp_xres); p = put_u(put_s(p, "X"), R.tp_yres);
        p = put_x(put_s(p, " V"), R.tp_cfg_ver, 2); line(4, b, WHITE);
    } else {
        line(3, "TACTIL NO RESPONDE", RED);
    }
    line(5, "BT ESP32...", GREY);
    esp_test();
    if (R.esp_state == 4) { p = put_x(put_x(put_s(b, "BT "), R.esp_mac_hi, 4), R.esp_mac_lo, 8); line(5, b, GREEN); }
    else if (R.esp_state == 3) line(5, "BT SYNC OK, SIN MAC", YELLOW);
    else if (R.esp_state == 2) { p = put_u(put_s(b, "BT HABLA SIN SYNC "), R.esp_rom_bytes); line(5, b, RED); }
    else line(5, "BT ESP32 MUDO", RED);
    line(6, "SD...", GREY);
    sd_test();
    if (R.sd_stage == 100) {
        p = put_u(put_s(b, "SD "), R.sd_mb >= 1024 ? R.sd_mb / 1024 : R.sd_mb);
        p = put_s(p, R.sd_mb >= 1024 ? "GB" : "MB");
        p = put_s(p, R.sd_sig == 0xAA55 ? " 4BIT MBR" : " 4BIT OK"); line(6, b, GREEN);
    } else if (R.sd_stage == 1) line(6, "SD NO HAY TARJETA", RED);
    else { p = put_u(put_s(b, "SD FALLA PASO "), R.sd_stage); line(6, b, RED); }
    lcd_fill(0, LINE(12) + 2, LCD_W, 1, GREY);
    lcd_text(4, LINE(12) + 6, "TOCA AQUI. VOL+ GUARDA", 1, GREY, BLACK);
    read_status(pin_get(GPIOA, 0), !pin_get(GPIOC, 3), !pin_get(GPIOC, 6));
    save_report();
    usb_bridge_start();                                /* desde aqui USART2 = puente USB <-> ESP32 (/dev/ttyACM0) */

    uint32_t t_ui = 0, t_tp = 0, t_save = 0, pressed_since = 0;
    int last_up = 0, last_dn = 0, last_btn = 0;
    static const uint16_t dot_col[] = { RED, GREEN, BLUE, YELLOW, MINT, PINK, WHITE };

    for (;;) {
        uint32_t now = ms;
        int up = !pin_get(GPIOC, 3), dn = !pin_get(GPIOC, 6), btn = pin_get(GPIOA, 0);
        if (up && !last_up) { R.n_volup++; t_save = now; }   /* VOL+ = guardar informe */
        if (dn && !last_dn) R.n_voldn++;
        if (btn && !last_btn) { R.n_btn++; pressed_since = now; }
        if (btn && now - pressed_since > 3000 && pressed_since) {   /* pulsacion larga = apagar (solo con bateria) */
            save_report();
            line(11, "APAGANDO...", PINK);
            delay_ms(300);
            pin_set(GPIOC, 2, 0);
            pressed_since = 0;
        }
        last_up = up; last_dn = dn; last_btn = btn;

        if (R.tp_addr && now - t_tp >= 20) {
            t_tp = now;
            uint8_t st;
            if (gt_read(R.tp_addr, 0x814E, &st, 1) && (st & 0x80)) {
                if ((st & 0x0F) > 0) {
                    uint8_t pt[4];
                    if (gt_read(R.tp_addr, 0x8150, pt, 4)) {
                        R.touch_x = pt[0] | (pt[1] << 8);
                        R.touch_y = pt[2] | (pt[3] << 8);
                        R.touches++;
                        uint32_t xr = R.tp_xres ? R.tp_xres : LCD_W, yr = R.tp_yres ? R.tp_yres : LCD_H;
                        int px = (int)(R.touch_x * LCD_W / xr), py = (int)(R.touch_y * LCD_H / yr);
                        lcd_fill(px - 2, py - 2, 5, 5, dot_col[R.touches / 20 % 7]);
                    }
                }
                gt_write1(R.tp_addr, 0x814E, 0);
            }
        }

        if (now - t_ui >= 200) {
            t_ui = now;
            read_status(btn, up, dn);
            int vbus = R.pins & 1, chg = (R.pins >> 1) & 1, pg = (R.pins >> 2) & 1;
            p = put_u(put_s(b, "X "), R.touch_x); p = put_u(put_s(p, " Y "), R.touch_y);
            p = put_u(put_s(p, " N"), R.touches); line(7, b, R.touches ? MINT : GREY);
            p = put_s(b, vbus ? "USB SI" : "USB NO"); p = put_s(p, pg ? " PG NO" : " PG SI");
            p = put_s(p, chg ? " CHG NO" : " CHG SI"); line(8, b, WHITE);
            p = put_u(put_s(b, "BAT "), R.vbat_mv / 1000); p = put_s(p, ".");
            p = put_u(p, R.vbat_mv / 100 % 10); p = put_u(p, R.vbat_mv / 10 % 10); p = put_s(p, " V");
            line(9, b, WHITE);
            p = put_u(put_s(b, "+"), R.n_volup); p = put_u(put_s(p, " -"), R.n_voldn);
            p = put_u(put_s(p, " ON"), R.n_btn);
            p = put_s(p, up ? " (+)" : ""); p = put_s(p, dn ? " (-)" : ""); p = put_s(p, btn ? " (ON)" : "");
            line(10, b, (up || dn || btn) ? YELLOW : WHITE);
            p = put_u(put_s(b, "T "), now / 1000); p = put_s(p, " S  GUARDADO "); p = put_u(p, R.saves);
            line(11, b, GREY);
        }

        if (t_save && now - t_save >= 300) { save_report(); t_save = 0; }
    }
}

/* ------------------------------------------------------------------ arranque */
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
void Reset_Handler(void)
{
    bootloader_check();                                /* salta a la ROM si se pidio el cargador DFU */
    uint32_t *s = &_sidata, *d = &_sdata;
    while (d < &_edata) *d++ = *s++;
    for (d = &_sbss; d < &_ebss; d++) *d = 0;
    main();
    for (;;) {}
}
void Default_Handler(void) { for (;;) {} }
__attribute__((section(".isr_vector"), used))
static void (*const vectors[16 + 68])(void) = {
    [0] = (void (*)(void))&_estack, Reset_Handler, Default_Handler, Default_Handler, Default_Handler,
    Default_Handler, Default_Handler, 0, 0, 0, 0, Default_Handler, Default_Handler, 0, Default_Handler,
    SysTick_Handler,
    [16 + 38] = USART2_IRQHandler,
    [16 + 67] = OTG_FS_IRQHandler,
};
