/* Euterpe - reproductor de la placa (player_* de model.h; el Bluetooth, bt_*, esta en bt.c).
 * La biblioteca es la real de la microSD (library.c) y la bateria la real (power.c).
 *
 * Musica: el STM32 no decodifica. Lee el MP3 de la microSD y se lo manda tal cual al ESP32 por el UART (ordenes y
 * formato en bt.c), a trozos y al ritmo que el ESP32 pide ($P: cuantos bytes admite en total). El ESP32 lo decodifica,
 * lo manda a los cascos y dice por que segundo va y cuando ha terminado. Sin cascos conectados no suena nada y la
 * cancion se queda donde esta. */
#include "model_board.h"
#include "bt.h"
#include "library.h"
#include "power.h"
#include "board.h"
#include "fat.h"
#include <stddef.h>

static player_t P = { .song = -1, .volume = 60, .battery = 0 };
const player_t *player_get(void) { return &P; }

static int count(void) { return lib_song_count(); }

/* ---------------------------------------------------------------- envio del MP3 al ESP32 */
#define CHUNK 512
#define LOST_MS 1500                    /* sin $P de este envio este tiempo: el ESP32 lo ha perdido (reinicio, corte) */
static fat_file_t file;
static bool stream_on;                  /* hay una cancion abierta para mandar */
static bool announced;                  /* el ESP32 ya sabe de este envio ($N) */
static bool eof, eof_told;              /* se acabo el fichero / ya se le ha dicho ($E) */
static bool told_playing;               /* lo ultimo que sabe el ESP32 de la pausa */
static bool stop_pending;               /* falta decirle que pare ($Q) */
static int seq;                         /* numero de envio, 1-99 */
static uint32_t sent, limit, last_p_ms;

static void stream_stop(void)
{
    if (stream_on && announced) stop_pending = true;
    stream_on = false;
}

/* abre la cancion actual por el segundo pos_s; el ESP32 se entera en model_audio_poll() */
static void stream_start(uint16_t pos_s)
{
    stream_on = false;
    P.pos_s = pos_s;
    if (P.song < 0 || P.song >= count()) return;
    const lib_file_t *lf = lib_file(P.song);
    uint32_t dur = lib_song(P.song)->dur_s, off = lf->audio_start;
    if (lf->audio_start >= lf->size) { P.playing = false; return; }        /* fichero sin audio */
    if (dur && pos_s < dur) off += (uint32_t)((uint64_t)(lf->size - lf->audio_start) * pos_s / dur);
    file = (fat_file_t){ .first = lf->cluster, .cluster = lf->cluster, .size = lf->size, .pos = 0 };
    if (!fat_seek(&file, off)) { P.playing = false; return; }              /* la microSD no se deja leer */
    seq = seq % 99 + 1;
    sent = limit = 0;
    eof = eof_told = announced = false;
    stop_pending = false;                              /* el $N que viene ya tira lo anterior */
    stream_on = true;
}

static void number(char **p, uint32_t v)
{
    char t[10];
    int n = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *(*p)++ = t[--n];
}

void model_audio_poll(void)
{
    if (!bt_audio_ready()) return;
    if (stop_pending) { if (!bt_audio_cmd("Q")) return; stop_pending = false; }
    if (!stream_on) return;
    if (announced && board_ms - last_p_ms > LOST_MS) stream_start(P.pos_s);    /* el ESP32 lo ha perdido: otra vez */
    if (!stream_on) return;
    if (!announced) {
        char b[24] = "N,", *p = b + 2;
        number(&p, (uint32_t)seq); *p++ = ',';
        number(&p, P.pos_s); *p++ = ',';
        *p++ = P.playing ? '1' : '0'; *p = 0;
        if (!bt_audio_cmd(b)) return;
        announced = true;
        told_playing = P.playing;
        last_p_ms = board_ms;
    }
    if (told_playing != P.playing) {
        if (!bt_audio_cmd(P.playing ? "A,1" : "A,0")) return;
        told_playing = P.playing;
    }
    static uint8_t buf[CHUNK];
    for (int k = 0; k < 3 && !eof && sent < limit; k++) {      /* como mucho 1,5 KB por vuelta */
        uint32_t want = limit - sent;
        if (want > CHUNK) want = CHUNK;
        uint32_t pos = file.pos, cluster = file.cluster;
        int n = fat_read(&file, buf, (int)want);
        if (n <= 0) { eof = true; break; }                     /* fin del fichero (o no se puede leer mas) */
        if (!bt_audio_data(buf, n)) { file.pos = pos; file.cluster = cluster; break; }   /* no cabia: luego */
        sent += (uint32_t)n;
    }
    if (eof && !eof_told && bt_audio_cmd("E")) eof_told = true;
}

/* $P del ESP32 */
void audio_progress(int n, uint32_t lim, uint32_t pos_s, bool ended)
{
    if (!stream_on || !announced || n != seq) return;
    last_p_ms = board_ms;
    limit = lim;
    P.pos_s = (uint16_t)(pos_s > 0xFFFF ? 0xFFFF : pos_s);
    if (ended && eof_told) {                           /* ha sonado entera */
        if (P.repeat == REPEAT_ONE) stream_start(0);
        else player_next();
    }
}

/* ---------------------------------------------------------------- orden aleatorio
 * Una permutacion de las canciones: perm(0), perm(1)... las recorre todas sin repetir ninguna, y "anterior" vuelve por
 * donde vino. Es una biyeccion sobre 2^k valores (xor con desplazamiento, por un impar, mas una constante) de la que se
 * descartan los que caen fuera (se vuelve a aplicar hasta caer dentro), asi que no gasta memoria. */
static uint32_t sh_mul = 1, sh_add, sh_mask, sh_shift = 1, sh_pos;
static int sh_count = -1;               /* numero de canciones para el que se barajo */

static uint32_t perm(uint32_t p)
{
    uint32_t x = p;
    do { x ^= x >> sh_shift; x = (x * sh_mul + sh_add) & sh_mask; } while (x >= (uint32_t)sh_count);
    return x;
}

/* baraja de nuevo y se coloca en la cancion actual, para seguir desde ella */
static void shuffle_deal(void)
{
    uint32_t r = board_ms * 2654435761u ^ REG(0xE0001004);     /* contador de ciclos de la CPU */
    r ^= r >> 15; r *= 2246822519u; r ^= r >> 13;
    int bits = 1;
    while ((1 << bits) < count()) bits++;
    sh_count = count();
    sh_mask = (1u << bits) - 1;
    sh_shift = (uint32_t)(bits + 1) / 2;
    sh_mul = (r | 1) & sh_mask;
    sh_add = (r >> 16) & sh_mask;
    sh_pos = 0;
    if (P.song >= 0) for (uint32_t p = 0; p < (uint32_t)sh_count; p++) if (perm(p) == (uint32_t)P.song) { sh_pos = p; break; }
}

static void step(int dir)                              /* +1 siguiente, -1 anterior */
{
    int n = count();
    if (P.song < 0 || !n) return;
    if (P.shuffle) {
        if (sh_count != n) shuffle_deal();             /* la biblioteca ha cambiado */
        sh_pos = (sh_pos + (uint32_t)(n + dir)) % (uint32_t)n;
        P.song = (int)perm(sh_pos);
    } else P.song = (P.song + n + dir) % n;
    stream_start(0);
}

/* ---------------------------------------------------------------- model.h */
void player_play(int s, queue_src_t q)
{
    (void)q;
    if (s < 0 || s >= count()) return;
    P.song = s; P.playing = true;
    if (P.shuffle) shuffle_deal();                     /* el orden aleatorio sigue desde la cancion elegida */
    stream_start(0);
}
void player_toggle(void) { if (P.song >= 0) P.playing = !P.playing; }
void player_next(void) { step(1); }
void player_prev(void) { step(-1); }
void player_seek(uint16_t s) { if (P.song >= 0) stream_start(s); }
void player_set_shuffle(bool on) { P.shuffle = on; if (on && count()) shuffle_deal(); }
void player_cycle_repeat(void) { P.repeat = (repeat_t)((P.repeat + 1) % 3); }

void player_set_volume(int v)
{
    P.volume = v < 0 ? 0 : v > 100 ? 100 : v;
    bt_set_volume(P.volume);                           /* el volumen lo aplica el ESP32 al audio que manda */
}

/* ---------------------------------------------------------------- cada segundo */
void model_tick_1s(void)
{
    uint32_t mv = power_vbat_mv();
    P.battery = power_percent(mv);
    P.charging = power_charging();
}

/* la microSD pasa al ordenador (modo disco USB): dejar de leerla */
void model_stop(void)
{
    stream_stop();
    P.song = -1; P.playing = false; P.pos_s = 0;
}

/* la biblioteca se ha vuelto a leer (tras el modo disco USB): los indices viejos ya no valen */
void model_library_changed(void) { model_stop(); }
