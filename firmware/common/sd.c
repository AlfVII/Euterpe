/* Euterpe - microSD por SDIO. Inicializacion basada en sd_test() de test_pantalla (que ya funciona en la placa);
 * los bloques se leen por DMA2 Stream 6 canal 4 con el SDIO como controlador de flujo, asi el FIFO no se desborda
 * aunque lleguen interrupciones (USB, DMA de la pantalla) y no hace falta cortarlas. El Stream 3 es de la pantalla. */
#include "sd.h"
#include "board.h"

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
#define CYC       REG(0xE0001004)                   /* DWT_CYCCNT */
#define DMA2_HISR  REG(0x40026404)
#define DMA2_HIFCR REG(0x4002640C)
#define S6_CR      REG(0x400264A0)
#define S6_NDTR    REG(0x400264A4)
#define S6_PAR     REG(0x400264A8)
#define S6_M0AR    REG(0x400264AC)
#define S6_FCR     REG(0x400264B4)

static bool hc;                                        /* SDHC/SDXC: direccion por bloques */
static uint32_t rca, size_mb, blocks, n_retries;

static int cmd(uint8_t idx, uint32_t arg, int resp, int ignore_crc)
{
    SD_ICR = 0x00C007FF;
    SD_ARG = arg;
    SD_CMD = idx | ((uint32_t)resp << 6) | (1u << 10);
    uint32_t t = CYC;
    while (CYC - t < board_sysclk / 10) {              /* 100 ms */
        uint32_t st = SD_STA;
        if (resp == 0) { if (st & (1u << 7)) return 1; continue; }
        if (st & (1u << 6)) return 1;                  /* CMDREND */
        if (st & (1u << 2)) return 0;                  /* CTIMEOUT */
        if (st & (1u << 0)) return ignore_crc;         /* CCRCFAIL (normal en R3) */
    }
    return 0;
}

static bool read_once(uint32_t lba, uint32_t *buf)
{
    S6_CR = 0; while (S6_CR & 1) {}
    DMA2_HIFCR = 0x3Du << 16;                          /* banderas del stream 6 */
    S6_PAR = SD_BASE + 0x80; S6_M0AR = (uint32_t)buf; S6_NDTR = 128;
    S6_FCR = (1u << 2) | 3;                            /* FIFO del DMA, umbral lleno */
    S6_CR = (4u << 25) | (1u << 23) | (1u << 21) | (2u << 16) | (2u << 13) | (2u << 11) | (1u << 10) | (1u << 5);
    /* canal 4, rafagas de 4 en memoria y periferico, prioridad alta, 32 bits, MINC, periferico->memoria, PFCTRL */
    S6_CR |= 1;
    SD_ICR = 0x00C007FF;
    SD_DTIMER = 0x00FFFFFF; SD_DLEN = 512;
    SD_DCTRL = 1 | 2 | (1u << 3) | (9u << 4);          /* DTEN, tarjeta -> STM32, DMAEN, bloques de 512 */
    bool ok = cmd(17, hc ? lba : lba * 512, 1, 0);
    if (ok) {
        uint32_t t0 = CYC;
        for (;;) {
            uint32_t st = SD_STA;
            if (st & ((1u << 1) | (1u << 3) | (1u << 5))) { ok = false; break; }   /* DCRCFAIL, DTIMEOUT, RXOVERR */
            if (st & (1u << 8)) break;                 /* DATAEND */
            if (CYC - t0 > board_sysclk / 10) { ok = false; break; }                /* 100 ms */
        }
        uint32_t t1 = CYC;                             /* el DMA vacia su FIFO un poco despues */
        while (ok && !(DMA2_HISR & (1u << 21))) if (CYC - t1 > board_sysclk / 1000) { ok = false; break; }
    }
    S6_CR = 0; while (S6_CR & 1) {}
    SD_DCTRL = 0;
    if (!ok) { cmd(12, 0, 1, 1); return false; }       /* STOP_TRANSMISSION por si la tarjeta seguia enviando */
    return true;
}

bool sd_read(uint32_t lba, void *buf)
{
    for (int i = 0; i < 4; i++) {
        if (read_once(lba, (uint32_t *)buf)) return true;
        n_retries++;
        delay_ms(2);
    }
    return false;
}

/* ---------------------------------------------------------------- escritura (modo disco USB)
 * CMD25 abierto: cada bloque se manda con su propia transferencia del DPSM (la tarjeta espera el bit de inicio
 * del siguiente todo lo que haga falta) y al final CMD12. Asi los datos pueden ir llegando del USB poco a poco. */
static bool wait_ready(uint32_t ms)                    /* CMD13 hasta estado tran (4) con READY_FOR_DATA */
{
    uint32_t t = board_ms;
    do {
        if (cmd(13, rca, 1, 0) && ((SD_RESP1 >> 9) & 0xF) == 4 && (SD_RESP1 & (1u << 8))) return true;
    } while (board_ms - t < ms);
    return false;
}

static bool wr_open;

bool sd_write_begin(uint32_t lba)
{
    if (!wait_ready(500)) return false;
    wr_open = cmd(25, hc ? lba : lba * 512, 1, 0) && !(SD_RESP1 & 0xFDF90000u);   /* bits de error de R1 */
    return wr_open;
}

bool sd_write_block(const void *buf)
{
    if (!wr_open) return false;
    uint32_t t0 = CYC;                                 /* la tarjeta pone READY_FOR_DATA cuando tiene sitio */
    while (!(cmd(13, rca, 1, 0) && (SD_RESP1 & (1u << 8)))) if (CYC - t0 > board_sysclk / 2) return false;
    S6_CR = 0; while (S6_CR & 1) {}
    DMA2_HIFCR = 0x3Du << 16;
    S6_PAR = SD_BASE + 0x80; S6_M0AR = (uint32_t)buf; S6_NDTR = 128;
    S6_FCR = (1u << 2) | 3;
    S6_CR = (4u << 25) | (1u << 23) | (1u << 21) | (2u << 16) | (2u << 13) | (2u << 11) | (1u << 10) | (1u << 6) | (1u << 5);
    /* igual que la lectura pero memoria->periferico */
    S6_CR |= 1;
    SD_ICR = 0x00C007FF;
    SD_DTIMER = 0x00FFFFFF; SD_DLEN = 512;
    SD_DCTRL = 1 | (1u << 3) | (9u << 4);              /* DTEN, STM32 -> tarjeta, DMAEN, 512 */
    bool ok = true;
    uint32_t t1 = CYC;
    for (;;) {
        uint32_t st = SD_STA;
        if (st & ((1u << 1) | (1u << 3) | (1u << 4))) { ok = false; break; }   /* DCRCFAIL, DTIMEOUT, TXUNDERR */
        if (st & (1u << 8)) break;                     /* DATAEND (token CRC recibido) */
        if (CYC - t1 > board_sysclk / 4) { ok = false; break; }
    }
    S6_CR = 0; while (S6_CR & 1) {}
    SD_DCTRL = 0;
    if (!ok) { n_retries++; cmd(12, 0, 1, 1); wr_open = false; wait_ready(500); }
    return ok;
}

bool sd_write_end(void)
{
    if (!wr_open) return false;
    wr_open = false;
    cmd(12, 0, 1, 1);                                  /* STOP_TRANSMISSION (R1b) */
    return wait_ready(1000);                           /* hasta que termine de programar */
}

uint32_t sd_size_mb(void) { return size_mb; }
uint32_t sd_blocks(void) { return blocks; }
uint32_t sd_errors(void) { return n_retries; }

int sd_init(void)
{
    static uint32_t b1[128], b4[128];
    if (!board_hse_ok) return SD_NO_CLOCK;             /* SDIO va con los 48 MHz del PLL */
    RCC_AHB1ENR |= (1u << 3) | (1u << 22);             /* GPIOD, DMA2 */
    RCC_APB2ENR |= 1u << 11;                           /* SDIO */
    for (int i = 8; i <= 12; i++) { pin_af(GPIOC, i, 12); pin_speed_high(GPIOC, i); }
    for (int i = 8; i <= 11; i++) pin_pull(GPIOC, i, PULL_UP);
    pin_af(GPIOD, 2, 12); pin_speed_high(GPIOD, 2); pin_pull(GPIOD, 2, PULL_UP);
    SD_POWER = 3; delay_ms(5);
    SD_CLKCR = 118 | (1u << 8);                        /* 48 MHz / 120 = 400 kHz */
    delay_ms(5);
    cmd(0, 0, 0, 0);
    int v2 = cmd(8, 0x1AA, 1, 0) && (SD_RESP1 & 0xFFF) == 0x1AA;
    uint32_t t = board_ms; int ready = 0, any = 0;
    while (board_ms - t < 1500) {
        if (!cmd(55, 0, 1, 0)) break;
        if (!cmd(41, 0x00FF8000 | (v2 ? 0x40000000u : 0), 1, 1)) break;
        any = 1;
        if (SD_RESP1 & 0x80000000u) { ready = 1; break; }
        delay_ms(10);
    }
    if (!any) return SD_NO_CARD;
    if (!ready) return SD_NOT_READY;
    hc = (SD_RESP1 >> 30) & 1;
    if (!cmd(2, 0, 3, 0)) return SD_FAIL_CID;
    if (!cmd(3, 0, 1, 0)) return SD_FAIL_RCA;
    rca = SD_RESP1 & 0xFFFF0000u;
    if (!cmd(9, rca, 3, 0)) return SD_FAIL_CSD;
    uint32_t s1 = SD_RESP1, s2 = SD_RESP2, s3 = SD_RESP3;
    if (hc) { blocks = ((((s2 & 0x3F) << 16) | (s3 >> 16)) + 1) * 1024; size_mb = blocks / 2048; }
    else {
        uint32_t c_size = ((s2 & 0x3FF) << 2) | (s3 >> 30), mult = (s3 >> 15) & 7, bl = (s1 >> 16) & 0xF;
        blocks = ((c_size + 1) << (mult + 2 + bl)) / 512;
        size_mb = blocks / 2048;
    }
    if (!cmd(7, rca, 1, 0)) return SD_FAIL_SELECT;
    cmd(16, 512, 1, 0);
    if (!sd_read(0, b1)) return SD_FAIL_READ1;
    if (!cmd(55, rca, 1, 0) || !cmd(6, 2, 1, 0)) return SD_FAIL_4BIT;
    SD_CLKCR = 2 | (1u << 8) | (1u << 11);             /* 4 bits, 48 MHz / 4 = 12 MHz */
    delay_ms(1);
    if (!sd_read(0, b4)) return SD_FAIL_READ4;
    for (int i = 0; i < 128; i++) if (b1[i] != b4[i]) return SD_FAIL_READ4;
    return SD_OK;
}
