/* Simulador de PC de la interfaz de Euterpe: sin ventana; pinta cada pantalla en memoria y la guarda como
 * imagen (PPM, luego make la pasa a PNG). Biblioteca, reproductor y Bluetooth son de mentira (model.h).
 * Uso: ./euterpe_sim <carpeta_salida> */
#include "lvgl.h"
#include "../ui/ui.h"
#include "../ui/model.h"
#include <stdio.h>
#include <string.h>

#include "../fake/fake_model.h"
#define P (*fake_player())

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

    lib_set_fav(13, true); lib_set_fav(24, true); lib_set_fav(7, true); lib_set_fav(38, true);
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
