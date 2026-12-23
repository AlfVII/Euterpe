/* Pantalla ST7789V 240 x 320 por SPI1 (PA4 CS, PA5 SCK, PA7 MOSI, PC4 DC, PC5 RST), luz en PA8 (Q1).
 * SPI a 48 MHz (APB2/2; el ST7789V admite 62,5 MHz al escribir). Los pixeles van por DMA2 Stream 3 canal 3
 * en tramas de 16 bits (el SPI saca primero el byte alto, como espera el ST7789): mientras tanto LVGL ya
 * dibuja la siguiente franja en el otro buffer. */
#include "board.h"
#include "lcd.h"

#define SPI1_CR1 REG(0x40013000)
#define SPI1_CR2 REG(0x40013004)
#define SPI1_SR  REG(0x40013008)
#define SPI1_DR  REG(0x4001300C)
#define SPE  (1u << 6)
#define DFF  (1u << 11)
#define DMA2_LISR  REG(0x40026400)
#define DMA2_LIFCR REG(0x40026408)
#define S3CR   REG(0x40026458)
#define S3NDTR REG(0x4002645C)
#define S3PAR  REG(0x40026460)
#define S3M0AR REG(0x40026464)
#define S3FCR  REG(0x4002646C)
#define NVIC_ISER1 REG(0xE000E104)

static void (*done_cb)(void);
static volatile bool busy;

static void spi_wait(void) { while (!(SPI1_SR & 2)) {} while (SPI1_SR & (1u << 7)) {} (void)SPI1_DR; (void)SPI1_SR; }
static void tx8(uint8_t b) { while (!(SPI1_SR & 2)) {} *(volatile uint8_t *)&SPI1_DR = b; }
#define CS(v) pin_set(GPIOA, 4, v)
#define DC(v) pin_set(GPIOC, 4, v)

static void cmd(uint8_t c) { spi_wait(); DC(0); CS(0); tx8(c); spi_wait(); DC(1); }
static void end(void) { spi_wait(); CS(1); }

static void width16(bool on)
{
    spi_wait();
    SPI1_CR1 &= ~SPE;
    if (on) SPI1_CR1 |= DFF; else SPI1_CR1 &= ~DFF;
    SPI1_CR1 |= SPE;
}

void lcd_init(void)
{
    pin_set(GPIOA, 4, 1); pin_mode(GPIOA, 4, PIN_OUT);
    pin_mode(GPIOC, 4, PIN_OUT); pin_mode(GPIOC, 5, PIN_OUT);
    pin_set(GPIOA, 8, 0); pin_mode(GPIOA, 8, PIN_OUT);
    pin_af(GPIOA, 5, 5); pin_af(GPIOA, 6, 5); pin_af(GPIOA, 7, 5);
    pin_speed_high(GPIOA, 5); pin_speed_high(GPIOA, 7);
    RCC_APB2ENR |= 1u << 12;                           /* SPI1 */
    RCC_AHB1ENR |= 1u << 22;                           /* DMA2 */
    /* maestro, SSM/SSI, modo 0, APB2/2 = 48 MHz (BR = 0) */
    SPI1_CR1 = (1u << 2) | (1u << 9) | (1u << 8) | SPE;
    S3PAR = (uint32_t)&SPI1_DR;
    S3FCR = 0;                                         /* modo directo */
    NVIC_ISER1 = 1u << (59 - 32);                      /* DMA2_Stream3 */

    pin_set(GPIOC, 5, 1); delay_ms(5);
    pin_set(GPIOC, 5, 0); delay_ms(20);
    pin_set(GPIOC, 5, 1); delay_ms(150);
    cmd(0x01); end(); delay_ms(150);                   /* SWRESET */
    cmd(0x11); end(); delay_ms(120);                   /* SLPOUT */
    cmd(0x3A); tx8(0x55); end();                       /* 16 bit/pixel */
    cmd(0x36); tx8(0x00); end();                       /* vertical, RGB */
    cmd(0x21); end();                                  /* INVON (IPS) */
    cmd(0x13); end();
    cmd(0x29); end();
}

void lcd_backlight(bool on) { pin_set(GPIOA, 8, on); }

void lcd_draw_async(int x1, int y1, int x2, int y2, const uint16_t *px, void (*done)(void))
{
    while (busy) {}
    cmd(0x2A); tx8(x1 >> 8); tx8(x1); tx8(x2 >> 8); tx8(x2);
    cmd(0x2B); tx8(y1 >> 8); tx8(y1); tx8(y2 >> 8); tx8(y2);
    cmd(0x2C);
    width16(true);
    busy = true;
    done_cb = done;
    DMA2_LIFCR = 0x3Du << 22;                          /* borrar banderas del stream 3 */
    S3M0AR = (uint32_t)px;
    S3NDTR = (uint32_t)(x2 - x1 + 1) * (y2 - y1 + 1);
    /* canal 3, prioridad alta, 16 bit memoria y periferico, MINC, memoria -> periferico, TCIE, EN */
    S3CR = (3u << 25) | (2u << 16) | (1u << 13) | (1u << 11) | (1u << 10) | (1u << 6) | (1u << 4) | 1u;
    SPI1_CR2 |= 1u << 1;                               /* TXDMAEN */
}

void DMA2_Stream3_IRQHandler(void)
{
    if (DMA2_LISR & (1u << 27)) {                      /* TCIF3 */
        DMA2_LIFCR = 0x3Du << 22;
        S3CR = 0;
        SPI1_CR2 &= ~(1u << 1);
        width16(false);                                /* espera a que salga la ultima trama */
        CS(1);
        busy = false;
        if (done_cb) done_cb();
    }
}

/* modo reposo del ST7789 (SLPIN/SLPOUT): conserva la imagen y gasta casi nada */
void lcd_sleep(bool sleep)
{
    while (busy) {}
    cmd(sleep ? 0x10 : 0x11);
    delay_ms(sleep ? 5 : 120);
}
