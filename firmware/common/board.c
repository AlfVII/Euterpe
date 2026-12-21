/* Euterpe - soporte comun de la placa: arranque, vectores, reloj 96 MHz, tiempo y pines. */
#include "board.h"

#define RCC_CR      REG(0x40023800)
#define RCC_PLLCFGR REG(0x40023804)
#define RCC_CFGR    REG(0x40023808)
#define FLASH_ACR   REG(0x40023C00)
#define PWR_CR      REG(0x40007000)
#define SYST_CSR  REG(0xE000E010)
#define SYST_RVR  REG(0xE000E014)
#define SYST_CVR  REG(0xE000E018)
#define DEMCR     REG(0xE000EDFC)
#define DWT_CTRL  REG(0xE0001000)
#define DWT_CYCCNT REG(0xE0001004)
#define U2_SR  REG(0x40004400)
#define U2_DR  REG(0x40004404)
#define U2_BRR REG(0x40004408)
#define U2_CR1 REG(0x4000440C)

volatile uint32_t board_ms;
uint32_t board_sysclk = 16000000;
bool board_hse_ok;
uint32_t usb_pclk1 = 16000000;          /* lo usa usb_dfu_rt.c para el baudrate del puente */

void SysTick_Handler(void) { board_ms++; }

void pin_mode(uint32_t p, int n, int m) { REG(p) = (REG(p) & ~(3u << (2 * n))) | ((uint32_t)m << (2 * n)); }
void pin_pull(uint32_t p, int n, int u) { REG(p + 0x0C) = (REG(p + 0x0C) & ~(3u << (2 * n))) | ((uint32_t)u << (2 * n)); }
void pin_speed_high(uint32_t p, int n) { REG(p + 0x08) |= 3u << (2 * n); }
void pin_od(uint32_t p, int n) { REG(p + 0x04) |= 1u << n; }
void pin_af(uint32_t p, int n, int af)
{
    uint32_t r = p + (n < 8 ? 0x20 : 0x24), sh = 4 * (n & 7);
    REG(r) = (REG(r) & ~(0xFu << sh)) | ((uint32_t)af << sh);
    pin_mode(p, n, PIN_AF);
}

void delay_ms(uint32_t d) { uint32_t t = board_ms; while (board_ms - t < d) {} }
void delay_us(uint32_t d) { uint32_t t = DWT_CYCCNT, n = d * (board_sysclk / 1000000); while (DWT_CYCCNT - t < n) {} }

static bool clock_init(void)
{
    RCC_CR |= 1u << 16;                                /* HSEON */
    uint32_t i;
    for (i = 0; i < 2000000 && !(RCC_CR & (1u << 17)); i++) {}
    if (!(RCC_CR & (1u << 17))) { RCC_CR &= ~(1u << 16); return false; }
    RCC_APB1ENR |= 1u << 28;
    PWR_CR |= 3u << 14;                                /* VOS escala 1 */
    FLASH_ACR = 3 | (1u << 8) | (1u << 9) | (1u << 10);
    /* 12 MHz /12 * 192 = 192 MHz; /2 = 96 MHz SYSCLK; /4 = 48 MHz USB/SDIO */
    RCC_PLLCFGR = 12 | (192u << 6) | (0u << 16) | (1u << 22) | (4u << 24) | (2u << 28);
    RCC_CR |= 1u << 24;
    while (!(RCC_CR & (1u << 25))) {}
    RCC_CFGR = (4u << 10) | 2;                         /* APB1 48 MHz, APB2 96 MHz */
    while (((RCC_CFGR >> 2) & 3) != 2) {}
    return true;
}

void board_init(void)
{
    RCC_AHB1ENR |= 0xF;                                /* GPIOA-D */
    pin_set(GPIOC, 2, 1); pin_mode(GPIOC, 2, PIN_OUT); /* PWR_HOLD: seguir encendida con bateria */
    board_hse_ok = clock_init();
    if (board_hse_ok) board_sysclk = 96000000;
    usb_pclk1 = board_hse_ok ? board_sysclk / 2 : board_sysclk;
    SYST_RVR = board_sysclk / 1000 - 1; SYST_CVR = 0; SYST_CSR = 7;
    DEMCR |= 1u << 24; DWT_CYCCNT = 0; DWT_CTRL |= 1;
    /* VOL- pulsado al encender = cargador USB-DFU de la ROM */
    pin_pull(GPIOC, 6, PULL_UP); pin_pull(GPIOC, 3, PULL_UP);
    delay_ms(5);
    if (!pin_get(GPIOC, 6)) { delay_ms(50); if (!pin_get(GPIOC, 6)) enter_bootloader(); }
}

void esp32_uart_init(void)
{
    RCC_APB1ENR |= 1u << 17;                           /* USART2 */
    pin_pull(GPIOA, 3, PULL_UP);
    pin_af(GPIOA, 2, 7); pin_af(GPIOA, 3, 7);
    U2_BRR = (usb_pclk1 + 57600) / 115200;
    U2_CR1 = (1u << 13) | (1u << 3) | (1u << 2);
    pin_set(GPIOC, 0, 1); pin_mode(GPIOC, 0, PIN_OUT);   /* EN alto: el ESP32 funciona */
    pin_mode(GPIOC, 1, PIN_IN);                        /* IO0 con su pull-up: arranque normal */
}

/* ---------------------------------------------------------------- arranque y vectores */
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _estack;
int main(void);
void bootloader_check(void);
void OTG_FS_IRQHandler(void);
void USART2_IRQHandler(void);
void DMA2_Stream3_IRQHandler(void) __attribute__((weak, alias("Default_Handler")));

void Reset_Handler(void)
{
    bootloader_check();                                /* salta a la ROM si se pidio el cargador DFU */
    uint32_t *s = &_sidata, *d = &_sdata;
    while (d < &_edata) *d++ = *s++;
    for (d = &_sbss; d < &_ebss; d++) *d = 0;
    REG(0xE000ED88) |= 0xFu << 20;                     /* FPU: CP10/CP11 acceso completo */
    main();
    for (;;) {}
}
void Default_Handler(void) { for (;;) {} }
void HardFault_Handler(void) { for (;;) {} }

__attribute__((section(".isr_vector"), used))
static void (*const vectors[16 + 68])(void) = {
    [0] = (void (*)(void))&_estack, Reset_Handler, Default_Handler, HardFault_Handler, Default_Handler,
    Default_Handler, Default_Handler, 0, 0, 0, 0, Default_Handler, Default_Handler, 0, Default_Handler,
    SysTick_Handler,
    [16 + 38] = USART2_IRQHandler,
    [16 + 59] = DMA2_Stream3_IRQHandler,
    [16 + 67] = OTG_FS_IRQHandler,
};
