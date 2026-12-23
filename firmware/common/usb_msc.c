/* Euterpe - microSD como disco USB: Bulk-Only Transport + subconjunto SCSI (el que usan Windows, Linux y macOS).
 * Doble bufer de 512 bytes: mientras el USB manda/recibe un bloque, la SD lee/escribe el otro. */
#include "usb_msc.h"
#include "sd.h"
#include "board.h"
#include <string.h>

#define OTG 0x50000000u
#define DIEPEMPMSK  REG(OTG + 0x834)
#define GRSTCTL     REG(OTG + 0x010)
#define DIEPCTL3    REG(OTG + 0x960)
#define DIEPINT3    REG(OTG + 0x968)
#define DIEPTSIZ3   REG(OTG + 0x970)
#define DTXFSTS3    REG(OTG + 0x978)
#define DOEPCTL3    REG(OTG + 0xB60)
#define DOEPINT3    REG(OTG + 0xB68)
#define DOEPTSIZ3   REG(OTG + 0xB70)
#define FIFO0       REG(OTG + 0x1000)
#define FIFO3       REG(OTG + 0x4000)
#define EPENA (1u << 31)
#define EPDIS (1u << 30)
#define SD0PID (1u << 28)
#define SNAK  (1u << 27)
#define CNAK  (1u << 26)
#define STALL (1u << 21)

static inline void irq_off(void) { __asm volatile ("cpsid i" ::: "memory"); }
static inline void irq_on(void) { __asm volatile ("cpsie i" ::: "memory"); }

/* ------------------------------------------------------------------ estado compartido con la interrupcion */
static uint32_t blk[2][128];                           /* bloques de datos */
static uint32_t cbw_buf[17];                           /* CBW (31 bytes) con holgura */
static uint32_t small[16];                             /* respuestas cortas y CSW */

static volatile bool conf, in_busy, out_busy, in_halt, out_halt;
static volatile uint32_t gen;                          /* cambia con cada reset/configuracion/BOT reset */
static uint8_t *volatile rx_ptr;
static volatile uint32_t rx_pos, rx_max;
static const uint8_t *tx_ptr;
static uint32_t tx_len, tx_pos;
volatile bool usb_suspended;

static void fill_fifo(void)                            /* en la interrupcion o con ellas cortadas */
{
    while (tx_pos < tx_len) {
        uint32_t n = tx_len - tx_pos; if (n > 64) n = 64;
        uint32_t w = (n + 3) / 4;
        if ((DTXFSTS3 & 0xFFFF) < w) break;
        const uint32_t *p = (const uint32_t *)(tx_ptr + tx_pos);
        for (uint32_t i = 0; i < w; i++) FIFO3 = p[i];
        tx_pos += n;
    }
    if (tx_pos < tx_len) DIEPEMPMSK |= 1u << 3; else DIEPEMPMSK &= ~(1u << 3);
}

static void in_send(const void *buf, uint32_t len)    /* buf alineado a 4 */
{
    irq_off();
    tx_ptr = buf; tx_len = len; tx_pos = 0; in_busy = true;
    uint32_t pk = len ? (len + 63) / 64 : 1;
    DIEPTSIZ3 = (pk << 19) | len;
    DIEPCTL3 |= EPENA | CNAK;
    fill_fifo();
    irq_on();
}

static void out_arm(void *buf, uint32_t len)          /* len multiplo de 64 */
{
    irq_off();
    rx_ptr = buf; rx_pos = 0; rx_max = len; out_busy = true;
    DOEPTSIZ3 = ((len / 64) << 19) | len;
    DOEPCTL3 |= EPENA | CNAK;
    irq_on();
}

void msc_rx(uint32_t bcnt)
{
    uint32_t w = (bcnt + 3) / 4;
    for (uint32_t i = 0; i < w; i++) {
        uint32_t v = FIFO0;
        if (rx_ptr && rx_pos + 4 * i + 4 <= rx_max + 4) ((uint32_t *)(rx_ptr + rx_pos))[i] = v;
    }
    rx_pos += bcnt;
}

void msc_out_irq(void)
{
    uint32_t e = DOEPINT3;
    DOEPINT3 = e;
    if (e & 1) out_busy = false;
}

void msc_in_irq(void)
{
    uint32_t e = DIEPINT3;
    DIEPINT3 = e & ~0x80u;
    if ((e & 0x80) && (DIEPEMPMSK & (1u << 3))) fill_fifo();
    if (e & 1) in_busy = false;
}

void msc_usb_reset(void)
{
    conf = false; gen++;
    in_busy = out_busy = in_halt = out_halt = false;
    DIEPEMPMSK &= ~(1u << 3);
    rx_ptr = 0;
}

static bool ejected;
void msc_usb_configured(void)
{
    DIEPCTL3 = 64 | (1u << 15) | (2u << 18) | (3u << 22) | SD0PID;   /* bulk, FIFO de TX 3 */
    DOEPCTL3 = 64 | (1u << 15) | (2u << 18) | SD0PID;
    in_busy = out_busy = in_halt = out_halt = false;
    ejected = false;
    gen++; conf = true;
}

void msc_bot_reset(void) { gen++; }

void msc_set_halt(uint8_t ep)
{
    if (ep == 0x83) { DIEPCTL3 |= STALL; in_halt = true; }
    else if (ep == 0x03) { DOEPCTL3 |= STALL; out_halt = true; }
}
void msc_clear_halt(uint8_t ep)
{
    if (ep == 0x83) { DIEPCTL3 = (DIEPCTL3 & ~STALL) | SD0PID; in_halt = false; }
    else if (ep == 0x03) { DOEPCTL3 = (DOEPCTL3 & ~STALL) | SD0PID; out_halt = false; }
}
bool msc_halted(uint8_t ep) { return ep == 0x83 ? in_halt : ep == 0x03 ? out_halt : false; }

/* ------------------------------------------------------------------ bucle principal */
static bool medium;
static uint32_t n_blocks, last_io;
static volatile bool used;                             /* algun comando con la tarjeta presente */
static enum { P_IDLE, P_CBW, P_CSW, P_CSW_WAIT, P_DEAD } phase;
static uint32_t seen_gen;
static uint32_t tag, dlen, residue;
static bool dir_in;
static uint8_t status, sk, asc, ascq;

void msc_set_medium(bool present, uint32_t blocks) { medium = present; n_blocks = blocks; }
bool msc_in_use(void) { return used && medium && !ejected; }
bool msc_ejected(void) { return ejected; }
void msc_eject(void) { ejected = true; used = false; }
uint32_t msc_last_io_ms(void) { return last_io; }

static bool alive(uint32_t g) { return conf && gen == g; }
static bool wait_in(uint32_t g) { while (in_busy) if (!alive(g)) return false; return true; }
static bool wait_out(uint32_t g) { while (out_busy) if (!alive(g)) return false; return true; }

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | p[2] << 8 | p[3]; }
static void put_be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }

static void sense(uint8_t k, uint8_t a, uint8_t q) { sk = k; asc = a; ascq = q; }

static void fail(uint8_t k, uint8_t a)                 /* comando fallido: cortar la fase de datos */
{
    sense(k, a, 0); status = 1; residue = dlen;
    if (dlen) msc_set_halt(dir_in ? 0x83 : 0x03);
}

static bool reply(uint32_t g, const void *data, uint32_t n)   /* respuesta corta (fase de datos IN) */
{
    if (!dlen) return true;
    if (!dir_in) { status = 2; residue = dlen; msc_set_halt(0x03); return true; }   /* error de fase */
    if (n > dlen) n = dlen;
    if (data != small) memcpy(small, data, n);
    in_send(small, n);
    if (!wait_in(g)) return false;
    residue = dlen - n;
    if (residue && (n % 64) == 0) msc_set_halt(0x83);  /* sin paquete corto que cierre la transferencia */
    return true;
}

static bool no_data(void)                              /* comando sin datos */
{
    if (dlen) { residue = dlen; msc_set_halt(dir_in ? 0x83 : 0x03); }
    return true;
}

static bool cmd_read(uint32_t g, uint32_t lba, uint32_t n)
{
    if (!dir_in || dlen < n * 512) { status = 2; residue = dlen; if (dlen) msc_set_halt(dir_in ? 0x83 : 0x03); return true; }
    if (!sd_read(lba, blk[0])) { fail(3, 0x11); return true; }
    for (uint32_t k = 0; k < n; k++) {
        if (!wait_in(g)) return false;
        in_send(blk[k & 1], 512);
        last_io = board_ms;
        if (k + 1 < n && !sd_read(lba + k + 1, blk[(k + 1) & 1])) {
            if (!wait_in(g)) return false;
            sense(3, 0x11, 0); status = 1; residue = dlen - (k + 1) * 512; msc_set_halt(0x83);
            return true;
        }
    }
    if (!wait_in(g)) return false;
    residue = dlen - n * 512;
    if (residue) msc_set_halt(0x83);
    return true;
}

static bool cmd_write(uint32_t g, uint32_t lba, uint32_t n)
{
    if (dir_in || dlen < n * 512) { status = 2; residue = dlen; if (dlen) msc_set_halt(dir_in ? 0x83 : 0x03); return true; }
    if (!n) return true;
    bool ok = sd_write_begin(lba), open = ok;
    out_arm(blk[0], 512);
    for (uint32_t k = 0; k < n; k++) {
        if (!wait_out(g)) { if (open) sd_write_end(); return false; }
        if (k + 1 < n) out_arm(blk[(k + 1) & 1], 512); /* el siguiente llega mientras se graba este */
        if (ok) { ok = sd_write_block(blk[k & 1]); if (!ok) open = false; }
        last_io = board_ms;
    }
    if (open) ok = sd_write_end() && ok;
    residue = dlen - n * 512;
    if (!ok) { sense(3, 0x0C, 0); status = 1; }
    return true;
}

static bool scsi(uint32_t g, const uint8_t *cb)
{
    uint8_t *r = (uint8_t *)small;
    if (medium && !ejected) used = true;
    bool ready = medium && !ejected;
    switch (cb[0]) {
    case 0x00:                                         /* TEST UNIT READY */
        if (!ready) fail(2, 0x3A);
        return no_data();
    case 0x03: {                                       /* REQUEST SENSE */
        memset(r, 0, 18);
        r[0] = 0x70; r[2] = sk; r[7] = 10; r[12] = asc; r[13] = ascq;
        sense(0, 0, 0);
        return reply(g, r, 18);
    }
    case 0x12: {                                       /* INQUIRY */
        if (cb[1] & 1) { fail(5, 0x24); return true; } /* paginas VPD: no */
        static const uint8_t inq[36] = { 0x00, 0x80, 0x04, 0x02, 31, 0, 0, 0,
            'E','u','t','e','r','p','e',' ', 'R','e','p','r','o','d','u','c','t','o','r',' ',' ',' ',' ',' ',
            '1','.','0','0' };
        return reply(g, inq, 36);
    }
    case 0x1A: {                                       /* MODE SENSE(6): sin proteccion de escritura */
        r[0] = 3; r[1] = 0; r[2] = 0; r[3] = 0;
        return reply(g, r, 4);
    }
    case 0x5A: {                                       /* MODE SENSE(10) */
        memset(r, 0, 8); r[1] = 6;
        return reply(g, r, 8);
    }
    case 0x1E:                                         /* PREVENT/ALLOW MEDIUM REMOVAL */
    case 0x2F:                                         /* VERIFY(10) */
    case 0x35:                                         /* SYNCHRONIZE CACHE: las escrituras ya estan en la tarjeta */
        return no_data();
    case 0x1B:                                         /* START STOP UNIT */
        if ((cb[4] & 2) && !(cb[4] & 1)) { ejected = true; used = false; }
        return no_data();
    case 0x25:                                         /* READ CAPACITY(10) */
        if (!ready) { fail(2, 0x3A); return true; }
        put_be32(r, n_blocks - 1); put_be32(r + 4, 512);
        return reply(g, r, 8);
    case 0x23:                                         /* READ FORMAT CAPACITIES */
        if (!ready) { fail(2, 0x3A); return true; }
        memset(r, 0, 12); r[3] = 8; put_be32(r + 4, n_blocks); r[8] = 2; r[10] = 2;   /* formateada, 512 */
        return reply(g, r, 12);
    case 0x28: case 0x2A: {                            /* READ(10) / WRITE(10) */
        uint32_t lba = be32(cb + 2), n = (uint32_t)cb[7] << 8 | cb[8];
        if (!ready) { fail(2, 0x3A); return true; }
        if (lba + n > n_blocks || lba + n < lba) { fail(5, 0x21); return true; }
        return cb[0] == 0x28 ? cmd_read(g, lba, n) : cmd_write(g, lba, n);
    }
    default:
        fail(5, 0x20);                                 /* comando no soportado */
        return true;
    }
}

void msc_poll(void)
{
    if (!conf) { phase = P_IDLE; return; }
    if (gen != seen_gen) {                             /* reset, nueva configuracion o BOT reset: empezar de cero */
        seen_gen = gen;
        /* abortar un IN a medias en el orden del manual (SNAK -> INEPNE -> EPDIS -> EPDISD -> vaciar FIFO),
         * con esperas acotadas y sin cortar interrupciones: antes una espera sin limite con ellas cortadas
         * podia dejar la placa colgada y sin USB */
        if (DIEPCTL3 & EPENA) {
            DIEPCTL3 |= SNAK;
            for (volatile int i = 0; i < 50000 && !(DIEPINT3 & (1u << 6)); i++) {}
            DIEPCTL3 |= EPDIS;
            for (volatile int i = 0; i < 50000 && (DIEPCTL3 & EPENA); i++) {}
            DIEPINT3 = (1u << 1) | (1u << 6);
            GRSTCTL = (3u << 6) | (1u << 5);
            for (volatile int i = 0; i < 50000 && (GRSTCTL & (1u << 5)); i++) {}
        }
        irq_off();
        in_busy = false; DIEPEMPMSK &= ~(1u << 3);
        rx_ptr = (uint8_t *)cbw_buf; rx_pos = 0; rx_max = 64;   /* lo que llegue ahora es un CBW */
        phase = out_busy ? P_CBW : P_IDLE;
        irq_on();
    }
    uint32_t g = seen_gen;
    switch (phase) {
    case P_IDLE:
        out_arm(cbw_buf, 64);
        phase = P_CBW;
        break;
    case P_CBW: {
        if (out_busy) break;
        const uint8_t *c = (const uint8_t *)cbw_buf;
        uint32_t len = rx_pos;
        if (len != 31 || c[0] != 'U' || c[1] != 'S' || c[2] != 'B' || c[3] != 'C') {
            msc_set_halt(0x83); msc_set_halt(0x03);    /* CBW invalido: esperar al reset del host */
            phase = P_DEAD;
            break;
        }
        memcpy(&tag, c + 4, 4); memcpy(&dlen, c + 8, 4);
        dir_in = c[12] & 0x80;
        residue = 0; status = 0;
        if (!scsi(g, c + 15) || !alive(g)) break;      /* abortado: lo recoge el siguiente msc_poll */
        phase = P_CSW;
    }   /* fallthrough */
    case P_CSW: {
        if (in_halt || in_busy) break;                 /* el host aun no ha limpiado el STALL */
        uint8_t *s = (uint8_t *)small;
        s[0] = 'U'; s[1] = 'S'; s[2] = 'B'; s[3] = 'S';
        memcpy(s + 4, &tag, 4); memcpy(s + 8, &residue, 4); s[12] = status;
        in_send(small, 13);
        phase = P_CSW_WAIT;
        break;
    }
    case P_CSW_WAIT:
        if (!in_busy) phase = P_IDLE;
        break;
    case P_DEAD:
        break;
    }
}
