/* Euterpe - reproductor y Bluetooth de la placa (player_* y bt_* de model.h).
 * La biblioteca es la real de la microSD (library.c) y la bateria la real (power.c). La reproduccion todavia es
 * simulada (avanza el tiempo, sin audio) hasta tener el decodificador MP3 y el I2S al ESP32; el Bluetooth tambien,
 * hasta tener el protocolo UART con el ESP32. */
#include "model_board.h"
#include "power.h"
#include <stddef.h>

static player_t P = { .song = -1, .volume = 60, .battery = 0 };
const player_t *player_get(void) { return &P; }

static int count(void) { return lib_song_count(); }
void player_play(int s, queue_src_t q) { (void)q; if (s < 0 || s >= count()) return; P.song = s; P.pos_s = 0; P.playing = true; }
void player_toggle(void) { if (P.song >= 0) P.playing = !P.playing; }
void player_next(void) { if (P.song >= 0 && count()) { P.song = (P.song + 1) % count(); P.pos_s = 0; } }
void player_prev(void) { if (P.song >= 0 && count()) { P.song = (P.song + count() - 1) % count(); P.pos_s = 0; } }
void player_seek(uint16_t s) { P.pos_s = s; }
void player_set_shuffle(bool on) { P.shuffle = on; }
void player_cycle_repeat(void) { P.repeat = (repeat_t)((P.repeat + 1) % 3); }

/* ---------------------------------------------------------------- Bluetooth (simulado de momento) */
static bt_state_t BT = BT_IDLE;
static bt_dev_t devs[] = { { "Cascos de prueba", -60, false } };
static int n_devs, connected = -1;
bt_state_t bt_state(void) { return BT; }
const char *bt_connected_name(void) { return connected >= 0 ? devs[connected].name : NULL; }
int bt_dev_count(void) { return n_devs; }
const bt_dev_t *bt_dev(int i) { return &devs[i]; }
void bt_scan(void) { BT = BT_SCANNING; n_devs = 1; }
void bt_connect(int i) { connected = i; BT = BT_CONNECTED; }
void bt_disconnect(void) { connected = -1; BT = BT_IDLE; }

/* ---------------------------------------------------------------- cada segundo */
void model_tick_1s(void)
{
    uint32_t mv = power_vbat_mv();
    P.battery = power_percent(mv);
    P.charging = power_charging();
    if (P.song < 0 || !P.playing) return;
    uint16_t dur = lib_song(P.song)->dur_s;
    if (++P.pos_s >= (dur ? dur : 180)) {
        if (P.repeat == REPEAT_ONE) P.pos_s = 0;
        else player_next();
    }
}

/* la biblioteca se ha vuelto a leer (tras el modo disco USB): los indices viejos ya no valen */
void model_library_changed(void)
{
    P.song = -1; P.playing = false; P.pos_s = 0;
}

void player_set_volume(int v)
{
    P.volume = v < 0 ? 0 : v > 100 ? 100 : v;
}
