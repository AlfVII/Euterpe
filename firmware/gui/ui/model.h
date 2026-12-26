/* Euterpe - lo que la interfaz necesita saber y puede pedir. La implementan el simulador de PC (sim/)
 * y, en la placa, el reproductor real (biblioteca de la microSD, decodificador MP3, ESP32 por UART). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* ---------------------------------------------------------------- biblioteca */
typedef struct {
    const char *title;
    const char *artist;
    uint16_t first_song;        /* las canciones de un album son consecutivas */
    uint16_t n_songs;
    uint32_t color;             /* color de la portada generada si no hay imagen (0xRRGGBB) */
    const void *cover;          /* lv_image_dsc_t de la portada, o NULL */
} album_t;

typedef struct {
    const char *title;
    uint16_t album;
    uint16_t dur_s;
} song_t;

int lib_album_count(void);
const album_t *lib_album(int i);
int lib_song_count(void);
const song_t *lib_song(int i);
int lib_recent_album(int k);    /* k-esimo album escuchado hace poco, -1 si no hay */
bool lib_is_fav(int song);
void lib_set_fav(int song, bool fav);

/* ---------------------------------------------------------------- reproductor */
typedef enum { REPEAT_OFF, REPEAT_ALL, REPEAT_ONE } repeat_t;
typedef enum { QUEUE_ALBUM, QUEUE_FAVS, QUEUE_ALL } queue_src_t;

typedef struct {
    int song;                   /* -1 = nada cargado */
    bool playing;
    bool shuffle;
    repeat_t repeat;
    uint16_t pos_s;
    uint8_t volume;             /* 0-100 */
    uint8_t battery;            /* 0-100 */
    bool charging;
} player_t;

const player_t *player_get(void);
void player_play(int song, queue_src_t from);
void player_toggle(void);
void player_next(void);
void player_prev(void);
void player_seek(uint16_t pos_s);
void player_set_shuffle(bool on);
void player_cycle_repeat(void);
void player_set_volume(int v);          /* 0-100; fuera de rango se recorta */

/* ---------------------------------------------------------------- Bluetooth (cascos) */
/* BT_UNAVAILABLE: el chip Bluetooth (ESP32) no responde. */
typedef enum { BT_IDLE, BT_SCANNING, BT_CONNECTING, BT_CONNECTED, BT_UNAVAILABLE } bt_state_t;

typedef struct {
    char name[32];
    int8_t rssi;                /* dBm; solo vale si has_rssi */
    bool known;                 /* ya emparejado antes */
    bool has_rssi;              /* visto en la busqueda (los ya emparejados salen aunque no se vean) */
} bt_dev_t;

bt_state_t bt_state(void);
const char *bt_connected_name(void);    /* los cascos conectados o a los que se esta conectando; NULL si no hay */
int bt_dev_count(void);
const bt_dev_t *bt_dev(int i);
uint32_t bt_revision(void);             /* cambia cuando cambia el estado o la lista: hay que redibujar */
void bt_scan(void);
void bt_connect(int i);
void bt_disconnect(void);
