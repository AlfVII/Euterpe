/* Euterpe - biblioteca, reproductor y Bluetooth DE MENTIRA (model.h), para el simulador de PC y para probar la
 * interfaz en la placa antes de tener la microSD y el audio. Nombres inventados. */
#include "../ui/model.h"
#include <stddef.h>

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
player_t *fake_player(void) { return &P; }
const player_t *player_get(void) { return &P; }
void player_play(int s, queue_src_t q) { (void)q; P.song = s; P.pos_s = 0; P.playing = true; }
void player_toggle(void) { P.playing = !P.playing; }
void player_next(void) { if (P.song >= 0) { P.song = (P.song + 1) % N_SONGS; P.pos_s = 0; } }
void player_prev(void) { if (P.song >= 0) { P.song = (P.song + N_SONGS - 1) % N_SONGS; P.pos_s = 0; } }
void player_seek(uint16_t s) { P.pos_s = s; }
void player_set_shuffle(bool on) { P.shuffle = on; }
void player_cycle_repeat(void) { P.repeat = (repeat_t)((P.repeat + 1) % 3); }
void player_set_volume(int v) { P.volume = v < 0 ? 0 : v > 100 ? 100 : v; }

static bt_state_t BT = BT_IDLE;
static bt_dev_t devs[] = { { "Cascos de \xC3\x9Arsula", -58, true, true }, { "JBL Tune 510BT", -67, false, true },
                           { "Altavoz sal\xC3\xB3n", -81, false, true } };
static int n_devs, connected = -1;
static uint32_t bt_rev;
uint32_t bt_revision(void) { return bt_rev; }
bt_state_t bt_state(void) { return BT; }
const char *bt_connected_name(void) { return connected >= 0 ? devs[connected].name : NULL; }
int bt_dev_count(void) { return n_devs; }
const bt_dev_t *bt_dev(int i) { return &devs[i]; }
void bt_scan(void) { BT = BT_SCANNING; n_devs = 3; bt_rev++; }
void bt_connect(int i) { connected = i; BT = BT_CONNECTED; bt_rev++; }
void bt_disconnect(void) { connected = -1; BT = BT_IDLE; bt_rev++; }


/* avanza la cancion en curso (la placa lo llama cada segundo mientras no hay audio real) */
void fake_tick_1s(void)
{
    if (P.song < 0 || !P.playing) return;
    if (++P.pos_s >= songs[P.song].dur_s) {
        if (P.repeat == REPEAT_ONE) P.pos_s = 0;
        else player_next();
    }
}
