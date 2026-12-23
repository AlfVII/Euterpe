/* Euterpe - resumen del arranque del reproductor en flash (sector 7, 0x08060000) para leerlo por DFU:
 *   make diag   (dfu-util -U + diag.py). Solo se escribe si cambia, para no gastar la flash. */
#include "diag.h"
#include "library.h"
#include "power.h"
#include "board.h"
#include <string.h>

#define DIAG_ADDR  0x08060000u
#define DIAG_MAGIC 0x4C505545u                         /* "EUPL" */
#define FLASH_KEYR REG(0x40023C04)
#define FLASH_SR   REG(0x40023C0C)
#define FLASH_CR   REG(0x40023C10)

typedef struct {
    uint32_t magic, sd, fat, size_mb, n_albums, n_songs, dirs, scan_ms, retries, pool_used, flags;
    uint32_t vbat_mv, charging, usb;
    struct { char title[40], artist[28]; uint32_t n_songs; } album[6];
    struct { char title[44]; uint32_t dur_s, album; } song[8];
    uint32_t rst_watchdog, rst_fault, fault_pc, fault_lr;  /* motivo del reinicio anterior */
} diag_t;
static diag_t D;

static void copy(char *d, const char *s, int n) { strncpy(d, s ? s : "", n - 1); d[n - 1] = 0; }
static void flash_wait(void) { while (FLASH_SR & (1u << 16)) {} }

void diag_save(void)
{
    const lib_status_t *s = lib_status();
    memset(&D, 0, sizeof D);
    D.magic = DIAG_MAGIC; D.sd = s->sd; D.fat = s->fat; D.size_mb = s->size_mb;
    D.n_albums = lib_album_count(); D.n_songs = lib_song_count(); D.dirs = s->dirs;
    D.scan_ms = s->scan_ms; D.retries = s->read_retries; D.pool_used = s->pool_used;
    D.flags = s->too_many | (s->pool_full << 1);
    D.vbat_mv = power_vbat_mv(); D.charging = power_charging(); D.usb = power_usb();
    D.rst_watchdog = board_reset.watchdog; D.rst_fault = board_reset.fault;
    D.fault_pc = board_reset.fault_pc; D.fault_lr = board_reset.fault_lr;
    for (int i = 0; i < 6 && i < lib_album_count(); i++) {
        copy(D.album[i].title, lib_album(i)->title, sizeof D.album[i].title);
        copy(D.album[i].artist, lib_album(i)->artist, sizeof D.album[i].artist);
        D.album[i].n_songs = lib_album(i)->n_songs;
    }
    for (int i = 0; i < 8 && i < lib_song_count(); i++) {
        copy(D.song[i].title, lib_song(i)->title, sizeof D.song[i].title);
        D.song[i].dur_s = lib_song(i)->dur_s; D.song[i].album = lib_song(i)->album;
    }
    /* la tension cambia un poco en cada arranque: comparar sin ella para no reescribir siempre */
    diag_t old; memcpy(&old, (const void *)DIAG_ADDR, sizeof old);
    old.vbat_mv = D.vbat_mv; old.charging = D.charging; old.usb = D.usb; old.scan_ms = D.scan_ms;
    if (!memcmp(&old, &D, sizeof D)) return;
    FLASH_KEYR = 0x45670123; FLASH_KEYR = 0xCDEF89AB;
    flash_wait();
    FLASH_SR = 0xF3;
    watchdog_kick();                                   /* el borrado del sector tarda ~1-2 s */
    FLASH_CR = (1u << 1) | (7u << 3) | (2u << 8);      /* SER, sector 7, x32 */
    FLASH_CR |= 1u << 16;                              /* STRT */
    flash_wait();
    watchdog_kick();
    FLASH_CR = (1u << 0) | (2u << 8);                  /* PG, x32 */
    const uint32_t *w = (const uint32_t *)&D;
    for (unsigned i = 0; i < sizeof D / 4; i++) { REG(DIAG_ADDR + 4 * i) = w[i]; flash_wait(); }
    FLASH_CR = 1u << 31;                               /* LOCK */
}
