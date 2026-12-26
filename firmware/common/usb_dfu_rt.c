/* USB FS (OTG_FS, PA11/PA12), dispositivo compuesto 1209:0001 (pid.codes, PID de pruebas privadas):
 *  - interfaces 0-1: puerto serie CDC-ACM (/dev/ttyACM0) puenteado con el UART0 del ESP32 (USART2, PA2/PA3).
 *    DTR/RTS mueven EN e IO0 del ESP32 igual que el circuito de autorreset clasico, asi esptool lo graba solo.
 *  - interfaz 2: DFU runtime. dfu-util le manda DFU_DETACH y el STM32 se reinicia en el cargador USB-DFU
 *    de su ROM (0x1FFF0000): se graba sin tocar BOOT ni RESET.
 *  - interfaz 3 (solo con -DUSB_MSC): la microSD como disco USB (usb_msc.c), EP3 bulk.
 * Necesita el reloj de 48 MHz del PLL (HSE). */
#include <stdint.h>
#ifdef USB_MSC
#include "usb_msc.h"
#endif

#define REG(a) (*(volatile uint32_t *)(a))
#define OTG 0x50000000u
#define GOTGCTL  REG(OTG + 0x000)
#define GAHBCFG  REG(OTG + 0x008)
#define GUSBCFG  REG(OTG + 0x00C)
#define GRSTCTL  REG(OTG + 0x010)
#define GINTSTS  REG(OTG + 0x014)
#define GINTMSK  REG(OTG + 0x018)
#define GRXSTSP  REG(OTG + 0x020)
#define GRXFSIZ  REG(OTG + 0x024)
#define DIEPTXF0 REG(OTG + 0x028)
#define GCCFG    REG(OTG + 0x038)
#define DIEPTXF(n) REG(OTG + 0x100 + 4 * (n))
#define DCFG     REG(OTG + 0x800)
#define DCTL     REG(OTG + 0x804)
#define DIEPMSK  REG(OTG + 0x810)
#define DOEPMSK  REG(OTG + 0x814)
#define DAINT    REG(OTG + 0x818)
#define DAINTMSK REG(OTG + 0x81C)
#define DIEPCTL(n)  REG(OTG + 0x900 + 0x20 * (n))
#define DIEPINT(n)  REG(OTG + 0x908 + 0x20 * (n))
#define DIEPTSIZ(n) REG(OTG + 0x910 + 0x20 * (n))
#define DOEPCTL(n)  REG(OTG + 0xB00 + 0x20 * (n))
#define DOEPINT(n)  REG(OTG + 0xB08 + 0x20 * (n))
#define DOEPTSIZ(n) REG(OTG + 0xB10 + 0x20 * (n))
#define PCGCCTL  REG(OTG + 0xE00)
#define FIFO(n)  REG(OTG + 0x1000 * ((n) + 1))

#define RCC_AHB1ENR REG(0x40023830)
#define RCC_AHB2ENR REG(0x40023834)
#define RCC_APB1ENR REG(0x40023840)
#define RCC_APB2ENR REG(0x40023844)
#define GPIOA 0x40020000u
#define GPIOC 0x40020800u
#define NVIC_ISER1 REG(0xE000E104)
#define NVIC_ISER2 REG(0xE000E108)
#define AIRCR REG(0xE000ED0C)
#define U2_SR  REG(0x40004400)
#define U2_DR  REG(0x40004404)
#define U2_BRR REG(0x40004408)
#define U2_CR1 REG(0x4000440C)

extern uint32_t usb_pclk1;                             /* main.c: reloj de APB1 para el baudrate */

/* ------------------------------------------------------------------ cargador de la ROM */
/* palabra magica al final de la RAM (fuera de .data/.bss y de la pila: ver el .ld) */
#define BOOT_MAGIC_ADDR 0x2003FFF0u
#define BOOT_MAGIC 0xB007DF11u

void enter_bootloader(void)
{
    REG(BOOT_MAGIC_ADDR) = BOOT_MAGIC;
    __asm volatile ("dsb");
    AIRCR = 0x05FA0004;                                /* SYSRESETREQ: todo el hardware vuelve a su estado de reset */
    for (;;) {}
}

/* llamada lo primero en Reset_Handler: si se pidio el cargador, saltar a la ROM con el hardware recien reseteado */
void bootloader_check(void)
{
    if (REG(BOOT_MAGIC_ADDR) != BOOT_MAGIC) return;
    REG(BOOT_MAGIC_ADDR) = 0;
    RCC_APB2ENR |= 1u << 14;                           /* SYSCFG */
    REG(0x40013800) = 1;                               /* MEMRMP: memoria de sistema en 0x00000000 */
    uint32_t sp = REG(0x1FFF0000), pc = REG(0x1FFF0004);
    __asm volatile ("msr msp, %0\n bx %1" :: "r"(sp), "r"(pc));
}

/* ------------------------------------------------------------------ descriptores */
#ifdef USB_MSC
#define BCD_HI 0x03                                    /* otra version: Windows vuelve a leer las interfaces */
#define CFG_LEN (93 + 23)
#define N_IF 4
#else
#define BCD_HI 0x02
#define CFG_LEN 93
#define N_IF 3
#endif
static const uint8_t dev_desc[18] = {
    18, 1, 0x00, 0x02, 0xEF, 0x02, 0x01, 64, 0x09, 0x12, 0x01, 0x00, 0x00, BCD_HI, 1, 2, 0, 1 };
static const uint8_t cfg_desc[CFG_LEN] = {
    9, 2, CFG_LEN, 0, N_IF, 1, 0, 0x80, 50,
    8, 0x0B, 0, 2, 0x02, 0x02, 0x01, 0,                /* IAD: interfaces 0-1 = CDC */
    9, 4, 0, 0, 1, 0x02, 0x02, 0x01, 3,                /* CDC comunicaciones */
    5, 0x24, 0x00, 0x10, 0x01,                         /* header 1.10 */
    5, 0x24, 0x01, 0x00, 1,                            /* call management */
    4, 0x24, 0x02, 0x02,                               /* ACM: line coding + control line state */
    5, 0x24, 0x06, 0, 1,                               /* union */
    7, 5, 0x82, 3, 8, 0, 255,                          /* EP2 IN interrupcion (no se usa) */
    9, 4, 1, 0, 2, 0x0A, 0, 0, 0,                      /* CDC datos */
    7, 5, 0x01, 2, 64, 0, 0,                           /* EP1 OUT bulk */
    7, 5, 0x81, 2, 64, 0, 0,                           /* EP1 IN bulk */
    9, 4, 2, 0, 0, 0xFE, 0x01, 0x01, 2,                /* DFU runtime */
    9, 0x21, 0x09, 0xE8, 0x03, 0x00, 0x08, 0x1A, 0x01, /* WillDetach|CanDnload, detach 1000 ms, 2048, DFU 1.1a */
#ifdef USB_MSC
    9, 4, 3, 0, 2, 0x08, 0x06, 0x50, 4,                /* Mass Storage, SCSI transparente, Bulk-Only */
    7, 5, 0x03, 2, 64, 0, 0,                           /* EP3 OUT bulk */
    7, 5, 0x83, 2, 64, 0, 0,                           /* EP3 IN bulk */
#endif
};
static const char *const strings[] = { 0, "Euterpe", "Euterpe (prueba)", "Euterpe ESP32 UART", "Euterpe microSD" };

/* ------------------------------------------------------------------ colas del puente */
#define QN 2048
typedef struct { uint8_t b[QN]; volatile uint32_t h, t; } queue_t;
static queue_t q_host2esp, q_esp2host;
static uint32_t q_count(queue_t *q) { return (q->h - q->t) & (QN - 1); }
static uint32_t q_free(queue_t *q) { return QN - 1 - q_count(q); }
static void q_put(queue_t *q, uint8_t c) { if (q_free(q)) { q->b[q->h] = c; q->h = (q->h + 1) & (QN - 1); } }
static uint8_t q_get(queue_t *q) { uint8_t c = q->b[q->t]; q->t = (q->t + 1) & (QN - 1); return c; }

static volatile int bridge_on, configured, in1_busy, out1_paused;
static uint8_t line_coding[7] = { 0x00, 0xC2, 0x01, 0x00, 0, 0, 8 };   /* 115200 8N1 */
volatile uint32_t usb_bridge_bytes_in, usb_bridge_bytes_out;
/* actividad del PC en el puente: bytes que ha mandado al ESP32, y tambien cada cambio de velocidad o de DTR/RTS
 * (un programa que abre el puerto: esptool, un monitor). Solo importa que cambie. */
volatile uint32_t usb_bridge_host_bytes;
void (*volatile usb_bridge_rx_tap)(uint8_t c);         /* cada byte que llega del ESP32, desde la interrupcion */

static void uart_set_baud(void)
{
    uint32_t baud = line_coding[0] | (line_coding[1] << 8) | (line_coding[2] << 16) | ((uint32_t)line_coding[3] << 24);
    if (baud < 1200 || baud > 3000000) return;
    U2_CR1 &= ~(1u << 13);
    U2_BRR = (usb_pclk1 + baud / 2) / baud;
    U2_CR1 |= 1u << 13;
}

/* DTR/RTS -> EN/IO0 como el circuito de dos transistores de las placas de desarrollo:
 * EN bajo si RTS y no DTR; IO0 bajo si DTR y no RTS (esptool: classic reset) */
static void control_lines(uint16_t v)
{
    int dtr = v & 1, rts = (v >> 1) & 1;
    if (!bridge_on) return;
    #define PIN(p, n, val) REG((p) + 0x18) = (val) ? (1u << (n)) : (1u << ((n) + 16))
    #define MODE(p, n, m) REG(p) = (REG(p) & ~(3u << (2 * (n)))) | ((uint32_t)(m) << (2 * (n)))
    PIN(GPIOC, 0, !(rts && !dtr)); MODE(GPIOC, 0, 1);
    if (dtr && !rts) { PIN(GPIOC, 1, 0); MODE(GPIOC, 1, 1); }
    else MODE(GPIOC, 1, 0);                            /* IO0 suelto: pull-up de 10k */
}

/* ------------------------------------------------------------------ EP0 */
static uint8_t buf[64];
static volatile int detach_pending, pending_line_coding;
static uint32_t setup[2];

static void fifo_write(int ep, const uint8_t *p, uint32_t len)
{
    for (uint32_t i = 0; i < len; i += 4) {
        uint32_t w = 0;
        for (uint32_t k = 0; k < 4 && i + k < len; k++) w |= (uint32_t)p[i + k] << (8 * k);
        FIFO(ep) = w;
    }
}
static void ep0_send(const void *data, uint32_t len, uint32_t wlen)
{
    if (len > wlen) len = wlen;
    if (len > 127) len = 127;                          /* XFRSIZ del EP0: 7 bits */
    uint32_t pk = len ? (len + 63) / 64 : 1;
    DIEPTSIZ(0) = (pk << 19) | len;
    DIEPCTL(0) |= (1u << 31) | (1u << 26);             /* EPENA, CNAK */
    fifo_write(0, data, len);
}
static void ep0_stall(void) { DIEPCTL(0) |= 1u << 21; DOEPCTL(0) |= 1u << 21; }
static void ep0_arm_out(void)
{
    DOEPTSIZ(0) = (3u << 29) | (1u << 19) | 64;
    DOEPCTL(0) |= (1u << 31) | (1u << 26);
}

static void ep1_arm_out(void)
{
    DOEPTSIZ(1) = (1u << 19) | 64;
    DOEPCTL(1) |= (1u << 31) | (1u << 26);
}
static void ep1_try_send(void)
{
    if (!configured || in1_busy) return;
    uint32_t n = q_count(&q_esp2host);
    if (!n) return;
    if (n > 64) n = 64;
    uint8_t tmp[64];
    for (uint32_t i = 0; i < n; i++) tmp[i] = q_get(&q_esp2host);
    in1_busy = 1;
    DIEPTSIZ(1) = (1u << 19) | n;
    DIEPCTL(1) |= (1u << 31) | (1u << 26);
    fifo_write(1, tmp, n);
    usb_bridge_bytes_out += n;
}

static void set_configuration(void)
{
#ifdef USB_MSC   /* 320 palabras de FIFO: RX 0-127, EP0 128-159, EP1 160-223, EP2 224-239, EP3 240-319 */
    DIEPTXF(1) = (64u << 16) | 160;
    DIEPTXF(2) = (16u << 16) | 224;
    DIEPTXF(3) = (80u << 16) | 240;
    msc_usb_configured();
#else
    DIEPTXF(1) = (64u << 16) | 192;                    /* EP1 IN: 64 palabras desde 192 */
    DIEPTXF(2) = (16u << 16) | 256;                    /* EP2 IN: 16 palabras desde 256 */
#endif
    DIEPCTL(1) = 64 | (1u << 15) | (2u << 18) | (1u << 22) | (1u << 28);   /* bulk, FIFO 1, DATA0 */
    DIEPCTL(2) = 8 | (1u << 15) | (3u << 18) | (2u << 22) | (1u << 28);    /* interrupcion, FIFO 2 */
    DOEPCTL(1) = 64 | (1u << 15) | (2u << 18) | (1u << 28);
    DAINTMSK = 1 | 2 | (1u << 16) | (1u << 17) | (1u << 3) | (1u << 19);
    in1_busy = 0; out1_paused = 0;
    configured = 1;
    ep1_arm_out();
}

static void handle_setup(void)
{
    uint8_t type = setup[0] & 0xFF, req = (setup[0] >> 8) & 0xFF;
    uint16_t value = setup[0] >> 16, index = setup[1] & 0xFFFF, wlen = setup[1] >> 16;
    switch ((type << 8) | req) {
    case 0x8006:                                       /* GET_DESCRIPTOR */
        switch (value >> 8) {
        case 1: ep0_send(dev_desc, sizeof dev_desc, wlen); return;
        case 2: ep0_send(cfg_desc, sizeof cfg_desc, wlen); return;
        case 3: {
            uint8_t i = value & 0xFF;
            if (i == 0) { static const uint8_t lang[4] = { 4, 3, 0x09, 0x04 }; ep0_send(lang, 4, wlen); return; }
            if (i >= sizeof strings / sizeof strings[0]) break;
            uint32_t n = 2;
            for (const char *s = strings[i]; *s && n < 62; s++) { buf[n++] = (uint8_t)*s; buf[n++] = 0; }
            buf[0] = (uint8_t)n; buf[1] = 3;
            ep0_send(buf, n, wlen); return;
        }
        }
        break;
    case 0x0005:                                       /* SET_ADDRESS */
        DCFG = (DCFG & ~(0x7Fu << 4)) | ((uint32_t)(value & 0x7F) << 4);
        ep0_send(0, 0, 0); return;
    case 0x0009: set_configuration(); ep0_send(0, 0, 0); return;
    case 0x010B: ep0_send(0, 0, 0); return;           /* SET_INTERFACE */
    case 0x8000: case 0x8100:                          /* GET_STATUS */
        buf[0] = buf[1] = 0; ep0_send(buf, 2, wlen); return;
#ifdef USB_MSC
    case 0x8200: buf[0] = msc_halted(index & 0xFF); buf[1] = 0; ep0_send(buf, 2, wlen); return;
    case 0x0201: if (value == 0) msc_clear_halt(index & 0xFF); ep0_send(0, 0, 0); return;   /* ENDPOINT_HALT */
    case 0x0203: if (value == 0) msc_set_halt(index & 0xFF); ep0_send(0, 0, 0); return;
#else
    case 0x8200: buf[0] = buf[1] = 0; ep0_send(buf, 2, wlen); return;
    case 0x0201: case 0x0203: ep0_send(0, 0, 0); return;   /* CLEAR/SET_FEATURE de endpoint */
#endif
    case 0x8008: buf[0] = 1; ep0_send(buf, 1, wlen); return;   /* GET_CONFIGURATION */
    case 0x810A: buf[0] = 0; ep0_send(buf, 1, wlen); return;   /* GET_INTERFACE */
    }
#ifdef USB_MSC
    if (index == 3) switch ((type << 8) | req) {       /* interfaz de disco */
    case 0x21FF: msc_bot_reset(); ep0_send(0, 0, 0); return;   /* Bulk-Only Mass Storage Reset */
    case 0xA1FE: buf[0] = 0; ep0_send(buf, 1, wlen); return;   /* Get Max LUN: una unidad */
    }
#endif
    if (index == 2) switch ((type << 8) | req) {       /* interfaz DFU */
    case 0x2100:                                       /* DFU_DETACH */
        detach_pending = 1;
        ep0_send(0, 0, 0); return;
    case 0xA103: {                                     /* DFU_GETSTATUS: OK, appIDLE */
        static const uint8_t st[6] = { 0, 10, 0, 0, 0, 0 };
        ep0_send(st, 6, wlen); return;
    }
    case 0xA105: buf[0] = 0; ep0_send(buf, 1, wlen); return;   /* DFU_GETSTATE: appIDLE */
    }
    else if (index == 0) switch ((type << 8) | req) {  /* interfaz CDC */
    case 0x2120: pending_line_coding = 1; return;      /* SET_LINE_CODING: llegan 7 bytes por EP0 OUT */
    case 0xA121: ep0_send(line_coding, 7, wlen); return;
    case 0x2122: control_lines(value); usb_bridge_host_bytes++; ep0_send(0, 0, 0); return;
    case 0x2123: ep0_send(0, 0, 0); return;           /* SEND_BREAK */
    }
    ep0_stall();
}

static void flush_fifos(void)
{
    GRSTCTL = (0x10u << 6) | (1u << 5);
    for (volatile int i = 0; i < 100000 && (GRSTCTL & (1u << 5)); i++) {}
    GRSTCTL = 1u << 4;
    for (volatile int i = 0; i < 100000 && (GRSTCTL & (1u << 4)); i++) {}
}

void usb_init(void)
{
    RCC_AHB1ENR |= 1;
    REG(GPIOA + 0x24) = (REG(GPIOA + 0x24) & ~0xFF000u) | (10u << 12) | (10u << 16);   /* PA11/PA12 AF10 */
    REG(GPIOA + 0x08) |= (3u << 22) | (3u << 24);
    REG(GPIOA + 0x00) = (REG(GPIOA + 0x00) & ~(0xFu << 22)) | (2u << 22) | (2u << 24);
    RCC_AHB2ENR |= 1u << 7;                            /* OTGFS */
    (void)RCC_AHB2ENR;

    while (!(GRSTCTL & (1u << 31))) {}                 /* AHBIDL */
    GRSTCTL |= 1;                                      /* CSRST */
    while (GRSTCTL & 1) {}
    for (volatile int i = 0; i < 100000; i++) {}

    GUSBCFG = (1u << 30) | (6u << 10) | (1u << 6);     /* solo dispositivo, TRDT 6, PHY interno */
    for (volatile int i = 0; i < 1000000; i++) {}      /* >25 ms para el cambio de modo */
    GCCFG = 1u << 16;                                  /* PWRDWN = transceptor encendido; sin deteccion de VBUS */
    GOTGCTL |= (1u << 6) | (1u << 7);                  /* B-session valida forzada */
    PCGCCTL = 0;
    DCFG = 3;                                          /* full speed */
    GRXFSIZ = 128;
#ifdef USB_MSC
    DIEPTXF0 = (32u << 16) | 128;
#else
    DIEPTXF0 = (64u << 16) | 128;
#endif
    flush_fifos();
    DIEPMSK = 1;                                       /* XFRC */
    DOEPMSK = 1 | (1u << 3);                           /* XFRC, STUP */
    GINTSTS = 0xFFFFFFFF;
    GINTMSK = (1u << 4) | (1u << 12) | (1u << 13) | (1u << 18) | (1u << 19)
#ifdef USB_MSC
            | (1u << 11) | (1u << 31)                  /* USBSUSP, WKUPINT */
#endif
            ;
    GAHBCFG = 1;
    NVIC_ISER2 = 1u << (67 - 64);
    DCTL &= ~2u;                                       /* conectar (quitar SDIS) */
}

/* puente USB <-> UART del ESP32, por interrupciones (USART2 = IRQ 38). Se llama cuando main.c ya no usa USART2. */
void usb_bridge_start(void)
{
    uart_set_baud();
    (void)U2_SR; (void)U2_DR;
    U2_CR1 |= 1u << 5;                                 /* RXNEIE */
    NVIC_ISER1 = 1u << (38 - 32);
    bridge_on = 1;
}

/* El propio STM32 habla con el ESP32 por el mismo UART: mete los bytes en la cola del PC -> ESP32.
 * Devuelve 0 si el puente no esta en marcha o no caben todos (no manda nada a medias). */
int usb_bridge_inject(const uint8_t *p, uint32_t n)
{
    if (!bridge_on) return 0;
    int ok = 0;
    __asm volatile ("cpsid i" ::: "memory");           /* la cola tambien la llenan/vacian las interrupciones */
    if (q_free(&q_host2esp) >= n) {
        for (uint32_t i = 0; i < n; i++) q_put(&q_host2esp, p[i]);
        U2_CR1 |= 1u << 7;                             /* TXEIE */
        ok = 1;
    }
    __asm volatile ("cpsie i" ::: "memory");
    return ok;
}

/* velocidad actual del UART del ESP32 (la cambia el PC con SET_LINE_CODING; esptool la deja en 460800) */
uint32_t usb_bridge_baud(void)
{
    return line_coding[0] | (line_coding[1] << 8) | (line_coding[2] << 16) | ((uint32_t)line_coding[3] << 24);
}
void usb_bridge_set_baud(uint32_t baud)
{
    __asm volatile ("cpsid i" ::: "memory");
    line_coding[0] = (uint8_t)baud; line_coding[1] = (uint8_t)(baud >> 8);
    line_coding[2] = (uint8_t)(baud >> 16); line_coding[3] = (uint8_t)(baud >> 24);
    uart_set_baud();
    __asm volatile ("cpsie i" ::: "memory");
}

void USART2_IRQHandler(void)
{
    uint32_t sr = U2_SR;
    if (sr & ((1u << 5) | (1u << 3))) {                /* RXNE / ORE */
        uint8_t c = (uint8_t)U2_DR;
        if (sr & (1u << 5)) {
            q_put(&q_esp2host, c); usb_bridge_bytes_in++;
            void (*tap)(uint8_t) = usb_bridge_rx_tap;
            if (tap) tap(c);
        }
        ep1_try_send();
    }
    if ((U2_CR1 & (1u << 7)) && (sr & (1u << 7))) {    /* TXE */
        if (q_count(&q_host2esp)) U2_DR = q_get(&q_host2esp);
        if (!q_count(&q_host2esp)) U2_CR1 &= ~(1u << 7);
        if (out1_paused && q_free(&q_host2esp) >= 64) { out1_paused = 0; ep1_arm_out(); }
    }
}

void OTG_FS_IRQHandler(void)
{
    uint32_t st = GINTSTS & GINTMSK;
    if (st & (1u << 12)) {                             /* USBRST */
        GINTSTS = 1u << 12;
        configured = 0;
#ifdef USB_MSC
        msc_usb_reset(); usb_suspended = 0;
#endif
        DCFG &= ~(0x7Fu << 4);
        DOEPCTL(0) |= 1u << 27;                        /* SNAK */
        DAINTMSK = 1 | (1u << 16);
        flush_fifos();
        ep0_arm_out();
    }
    if (st & (1u << 13)) {                             /* ENUMDNE */
        GINTSTS = 1u << 13;
        DIEPCTL(0) &= ~3u;                             /* MPSIZ 64 */
        DCTL |= 1u << 8;                               /* CGINAK */
        ep0_arm_out();
    }
#ifdef USB_MSC
    if (st & (1u << 11)) { GINTSTS = 1u << 11; usb_suspended = 1; }
    if (st & (1u << 31)) { GINTSTS = 1u << 31; usb_suspended = 0; }
#endif
    while (GINTSTS & (1u << 4)) {                      /* RXFLVL */
        uint32_t s = GRXSTSP, ep = s & 0xF, bcnt = (s >> 4) & 0x7FF, pkt = (s >> 17) & 0xF;
        if (pkt == 6) { setup[0] = FIFO(0); setup[1] = FIFO(0); }
#ifdef USB_MSC
        else if (pkt == 2 && ep == 3) msc_rx(bcnt);
#endif
        else if (pkt == 2) {
            for (uint32_t i = 0; i < bcnt; i += 4) {
                uint32_t w = FIFO(0);
                for (uint32_t k = 0; k < 4 && i + k < bcnt; k++) {
                    uint8_t c = (uint8_t)(w >> (8 * k));
                    if (ep == 0 && i + k < 7) line_coding[i + k] = c;
                    else if (ep == 1 && bridge_on) { q_put(&q_host2esp, c); usb_bridge_host_bytes++; }
                }
            }
            if (ep == 1 && bcnt && bridge_on) U2_CR1 |= 1u << 7;   /* TXEIE: empezar a enviar al ESP32 */
        }
    }
    if (st & (1u << 19)) {                             /* OEPINT */
        uint32_t d = DAINT;
        if (d & (1u << 16)) {
            uint32_t e = DOEPINT(0);
            DOEPINT(0) = e;
            if (e & (1u << 3)) handle_setup();
            else if ((e & 1) && pending_line_coding) { pending_line_coding = 0; uart_set_baud(); usb_bridge_host_bytes++; ep0_send(0, 0, 0); }
            if (e & ((1u << 3) | 1)) ep0_arm_out();
        }
        if (d & (1u << 17)) {
            uint32_t e = DOEPINT(1);
            DOEPINT(1) = e;
            if (e & 1) {
                if (q_free(&q_host2esp) >= 64) ep1_arm_out();
                else out1_paused = 1;
            }
        }
#ifdef USB_MSC
        if (d & (1u << 19)) msc_out_irq();
#endif
    }
    if (st & (1u << 18)) {                             /* IEPINT */
        uint32_t d = DAINT;
        if (d & 1) {
            uint32_t e = DIEPINT(0);
            DIEPINT(0) = e;
            if ((e & 1) && detach_pending) enter_bootloader();   /* estado del DETACH ya confirmado al host */
        }
        if (d & 2) {
            uint32_t e = DIEPINT(1);
            DIEPINT(1) = e;
            if (e & 1) { in1_busy = 0; ep1_try_send(); }
        }
#ifdef USB_MSC
        if (d & (1u << 3)) msc_in_irq();
#endif
    }
}
