/* Simulador de PC de la interfaz de Euterpe: sin ventana; pinta cada pantalla en memoria y la guarda como
 * imagen (PPM, luego make la pasa a PNG). Biblioteca, reproductor y Bluetooth son de mentira (model.h).
 * Uso: ./euterpe_sim <carpeta_salida> */
#include "lvgl.h"
#include "../ui/ui.h"
#include "../ui/model.h"
#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------- biblioteca inventada */
static album_t albums[] = {
    { "Canciones del Bosque", "Los Zorros Azules", 0, 6, 0x2E8B57, NULL },
    { "Viaje a la Luna", "Capit\xC3\xA1n Cometa", 6, 5, 0x3B4CC0, NULL },
    { "Fiesta de Pijamas", "Las Estrellitas", 11, 7, 0xD94F8C, NULL },
    { "Dragones y Castillos", "Banda del Drag\xC3\xB3n", 18, 5, 0xB8452C, NULL },
    { "Bajo el Mar", "Marina y los Delfines", 23, 6, 0x1E88A8, NULL },
    { "Rock de Robots", "Los Tornillos", 29, 4, 0x6A6F78, NULL },
    { "Nieve y Chocolate", "Coro de Invierno", 33, 5, 0x8E5BD0, NULL },
    { "Superh\xC3\xA9roes", "Capit\xC3\xA1n Cometa", 38, 4, 0xE0A21B, NULL },
};
static song_t songs[] = {
    { "El zorro que bailaba", 0, 185 }, { "Hojas de oto\xC3\xB1o", 0, 201 }, { "Corre, conejo, corre", 0, 154 },
    { "La lechuza sabia", 0, 222 }, { "Lluvia en el bosque", 0, 197 }, { "Buenas noches, \xC3\xA1rboles", 0, 240 },
    { "Cuenta atr\xC3\xA1s", 1, 178 }, { "Saltando en la Luna", 1, 203 }, { "Mi cohete de cart\xC3\xB3n", 1, 191 },
    { "Estrellas fugaces", 1, 226 }, { "Vuelta a casa", 1, 249 },
    { "Batalla de almohadas", 2, 162 }, { "Palomitas a medianoche", 2, 175 }, { "Linternas bajo la manta", 2, 210 },
    { "Secretos y risas", 2, 188 }, { "Baile en calcetines", 2, 169 }, { "La peli de miedo", 2, 233 },
    { "Dormidas al amanecer", 2, 251 },
    { "El drag\xC3\xB3n t\xC3\xADmido", 3, 214 }, { "Torres de arena", 3, 186 }, { "La princesa caballera", 3, 228 },
    { "Fuego y malvaviscos", 3, 197 }, { "El tesoro escondido", 3, 245 },
    { "Hola, pulpo", 4, 171 }, { "Medusas de colores", 4, 199 }, { "El submarino amarillo", 4, 207 },
    { "Tortugas viajeras", 4, 220 }, { "La canci\xC3\xB3n de la ballena", 4, 263 }, { "Arrecife", 4, 184 },
    { "Bip bop", 5, 158 }, { "Robot con hipo", 5, 176 }, { "Aceite y tuercas", 5, 194 }, { "Baile mec\xC3\xA1nico", 5, 202 },
    { "Mu\xC3\xB1\x65\x63os de nieve", 6, 189 }, { "Chocolate caliente", 6, 177 }, { "Trineo veloz", 6, 168 },
    { "Ping\xC3\xBCinos en fila", 6, 205 }, { "Noche de Reyes", 6, 236 },
    { "S\xC3\xBAper capa", 7, 181 }, { "Rayo l\xC3\xA1ser", 7, 166 }, { "Al rescate", 7, 199 }, { "H\xC3\xA9roe de verdad", 7, 228 },
};
#define N_ALBUMS ((int)(sizeof albums / sizeof albums[0]))
#define N_SONGS ((int)(sizeof songs / sizeof songs[0]))
static bool favs[N_SONGS];
static const int recent[] = { 2, 0, 4, 7, 1, 3 };

int lib_album_count(void) { return N_ALBUMS; }
const album_t *lib_album(int i) { return &albums[i]; }
int lib_song_count(void) { return N_SONGS; }
const song_t *lib_song(int i) { return &songs[i]; }
int lib_recent_album(int k) { return k < 6 ? recent[k] : -1; }
bool lib_is_fav(int s) { return favs[s]; }
void lib_set_fav(int s, bool f) { favs[s] = f; }

static player_t P = { .song = -1, .volume = 60, .battery = 78 };
const player_t *player_get(void) { return &P; }
void player_play(int s, queue_src_t q) { (void)q; P.song = s; P.pos_s = 0; P.playing = true; }
void player_toggle(void) { P.playing = !P.playing; }
void player_next(void) { if (P.song >= 0) { P.song = (P.song + 1) % N_SONGS; P.pos_s = 0; } }
void player_prev(void) { if (P.song >= 0) { P.song = (P.song + N_SONGS - 1) % N_SONGS; P.pos_s = 0; } }
void player_seek(uint16_t s) { P.pos_s = s; }
void player_set_shuffle(bool on) { P.shuffle = on; }
void player_cycle_repeat(void) { P.repeat = (repeat_t)((P.repeat + 1) % 3); }

static bt_state_t BT = BT_IDLE;
static bt_dev_t devs[] = { { "Cascos de Luc\xC3\xAD" "a", -58, true }, { "JBL Tune 510BT", -67, false }, { "Altavoz sal\xC3\xB3n", -81, false } };
static int n_devs, connected = -1;
bt_state_t bt_state(void) { return BT; }
const char *bt_connected_name(void) { return connected >= 0 ? devs[connected].name : NULL; }
int bt_dev_count(void) { return n_devs; }
const bt_dev_t *bt_dev(int i) { return &devs[i]; }
void bt_scan(void) { BT = BT_SCANNING; n_devs = 3; }
void bt_connect(int i) { connected = i; BT = BT_CONNECTED; }
void bt_disconnect(void) { connected = -1; BT = BT_IDLE; }

/* ---------------------------------------------------------------- pantalla en memoria */
#define W 240
#define H 320
static uint16_t fb[W * H];
static uint16_t drawbuf[W * H];
static uint32_t now_ms;
static uint32_t tick(void) { return now_ms; }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *p = (const uint16_t *)px;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) fb[y * W + x] = *p++;
    lv_display_flush_ready(d);
}
static void run(uint32_t ms) { for (uint32_t t = 0; t < ms; t += 10) { now_ms += 10; lv_timer_handler(); } }

static const char *outdir = ".";
static void shot(const char *name)
{
    run(300);
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(NULL);
    char path[256];
    snprintf(path, sizeof path, "%s/%s.ppm", outdir, name);
    FILE *f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6 %d %d 255\n", W, H);
    for (int i = 0; i < W * H; i++) {
        uint16_t c = fb[i];
        uint8_t rgb[3] = { (uint8_t)((c >> 11) << 3 | (c >> 13)), (uint8_t)(((c >> 5) & 63) << 2 | ((c >> 9) & 3)),
                           (uint8_t)((c & 31) << 3 | ((c >> 2) & 7)) };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    lv_mem_monitor_t m;
    lv_mem_monitor(&m);
    printf("  %-40s LVGL RAM: usada %u KB, pico %u KB, fragm %u%%\n", path, (unsigned)((m.total_size - m.free_size) / 1024),
           (unsigned)(m.max_used / 1024), m.frag_pct);
}

int main(int argc, char **argv)
{
    if (argc > 1) outdir = argv[1];
    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, drawbuf, NULL, sizeof drawbuf, LV_DISPLAY_RENDER_MODE_FULL);
    lv_display_set_flush_cb(d, flush);

    favs[13] = favs[24] = favs[7] = favs[38] = true;
    ui_init();
    shot("00_inicio_vacio");

    bt_scan(); bt_connect(0);
    player_play(13, QUEUE_ALBUM); P.pos_s = 74;
    ui_refresh();
    shot("01_inicio");
    ui_open_album(2);
    shot("02_album");
    ui_show_now_playing(true);
    shot("03_reproduciendo");
    P.playing = false; P.shuffle = true; P.repeat = REPEAT_ALL;
    ui_refresh();
    shot("04_reproduciendo_pausa");
    ui_show_now_playing(false);
    P.playing = true;
    ui_goto(TAB_LIBRARY);
    shot("05_biblioteca");
    ui_goto(TAB_FAVS);
    shot("06_favoritos");
    ui_goto(TAB_BT);
    shot("07_cascos_conectados");
    bt_disconnect(); bt_scan();
    ui_goto(TAB_BT);
    ui_refresh();
    shot("08_cascos_buscando");
    return 0;
}
