/* Euterpe - interfaz del reproductor (LVGL 9, pantalla vertical 240 x 320).
 * Estilo "armadura": metal oscuro remachado y verde, como la carcasa impresa.
 * Organizacion tipo app de musica: Inicio / Biblioteca / Favoritos / Cascos, minirreproductor encima de las
 * pestanas y pantalla "Reproduciendo" a pantalla completa. Todo el estado viene de model.h. */
#include "ui.h"
#include "model.h"
#include <string.h>

/* ---------------------------------------------------------------- paleta */
#define C_BG_TOP   0x15181B
#define C_BG_BOT   0x0C0E10
#define C_PANEL    0x1E2226
#define C_PANEL2   0x171A1D
#define C_EDGE     0x2D343A
#define C_METAL_HI 0x4A535B
#define C_METAL_LO 0x23292E
#define C_RIVET    0x7A858F
#define C_GREEN    0x4CC764
#define C_GREEN_DK 0x1E5A2F
#define C_TEXT     0xE8ECEF
#define C_TEXT2    0x98A3AC
#define C_HEART    0x4CC764

#define W 240
#define H 320
#define STATUS_H 22
#define NAV_H 46
#define MINI_H 46

static lv_obj_t *scr, *status_bt, *status_bat, *content, *mini, *nav, *np;
static lv_obj_t *nav_btn[4];
static lv_obj_t *mini_cover, *mini_title, *mini_artist, *mini_play, *mini_bar;
static lv_obj_t *np_cover, *np_title, *np_artist, *np_heart, *np_slider, *np_pos, *np_dur, *np_play, *np_shuffle, *np_repeat, *np_album, *np_bt;
static lv_obj_t *np_vol, *bt_vol;       /* barras de volumen: en Reproduciendo y en Cascos (esta, solo conectado) */
static ui_tab_t cur_tab;
static int cur_album = -1;              /* album abierto en la pestana actual (-1 = lista) */
static int lib_view;                    /* 0 albumes, 1 artistas, 2 canciones */
static int shown_song = -2;

static void build_content(void);
static void np_refresh(bool full);

/* ---------------------------------------------------------------- utilidades de estilo */
static lv_obj_t *box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, const char *txt)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, txt);
    return l;
}

/* texto de una (o n) lineas con "..." al final: LVGL 9 necesita ancho Y alto fijos para cortar */
static void dots(lv_obj_t *l, int width, int lines)
{
    lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
    lv_obj_set_size(l, width, lines * lv_font_get_line_height(lv_obj_get_style_text_font(l, 0)));
}

static void metal_plate(lv_obj_t *o, bool top_edge)
{
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(C_METAL_HI), 0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(C_METAL_LO), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(0x5E6871), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_border_side(o, top_edge ? LV_BORDER_SIDE_TOP : LV_BORDER_SIDE_BOTTOM, 0);
}

static void rivet(lv_obj_t *parent, lv_align_t al, int x, int y)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_size(r, 5, 5);
    lv_obj_set_style_radius(r, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(0xA7B1BA), 0);
    lv_obj_set_style_bg_grad_color(r, lv_color_hex(0x3A4148), 0);
    lv_obj_set_style_bg_grad_dir(r, LV_GRAD_DIR_VER, 0);
    lv_obj_align(r, al, x, y);
}

static void card_style(lv_obj_t *o, int radius)
{
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(C_PANEL), 0);
    lv_obj_set_style_bg_grad_color(o, lv_color_hex(C_PANEL2), 0);
    lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_color(o, lv_color_hex(C_EDGE), 0);
    lv_obj_set_style_border_width(o, 1, 0);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, lv_color_hex(0x2A3036), LV_STATE_PRESSED);
}

/* portada: la imagen del album o, si no hay, una generada con su color y sus iniciales */
static lv_obj_t *cover(lv_obj_t *parent, int album, int size)
{
    const album_t *a = lib_album(album);
    lv_obj_t *c = box(parent);
    lv_obj_set_size(c, size, size);
    lv_obj_set_style_radius(c, size >= 80 ? 6 : 3, 0);
    lv_obj_set_clickable(c, false);
    if (a->cover) {
        lv_obj_set_style_clip_corner(c, true, 0);     /* recortar esquinas cuesta: solo con imagen */
        lv_obj_t *img = lv_image_create(c);
        lv_image_set_src(img, a->cover);
        lv_obj_center(img);
        return c;
    }
    lv_color_t col = lv_color_hex(a->color);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, lv_color_lighten(col, 40), 0);
    lv_obj_set_style_bg_grad_color(c, lv_color_darken(col, 120), 0);
    lv_obj_set_style_bg_grad_dir(c, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_color(c, lv_color_lighten(col, 90), 0);
    lv_obj_set_style_border_width(c, size >= 80 ? 2 : 1, 0);
    lv_obj_set_style_border_opa(c, LV_OPA_50, 0);
    char ini[8] = { 0 };
    int n = 0;
    for (const char *p = a->title; *p && n < 2; p++)       /* iniciales de las dos primeras palabras */
        if ((p == a->title || p[-1] == ' ') && *p != ' ' && (unsigned char)*p < 0x80) ini[n++] = *p;
    const lv_font_t *f = size >= 80 ? &noto_b22 : size >= 40 ? &noto_b16 : &noto_12;
    lv_obj_t *l = label(c, f, 0xFFFFFF, size >= 30 ? ini : "\xE2\x99\xAA");
    lv_obj_set_style_text_opa(l, LV_OPA_90, 0);
    lv_obj_center(l);
    if (size >= 80) {                                       /* nota musical decorativa */
        lv_obj_t *m = label(c, &noto_b16, 0xFFFFFF, "\xE2\x99\xAA");
        lv_obj_set_style_text_opa(m, LV_OPA_40, 0);
        lv_obj_align(m, LV_ALIGN_BOTTOM_RIGHT, -6, -4);
    }
    return c;
}

static void fmt_time(char *b, int s) { lv_snprintf(b, 8, "%d:%02d", s / 60, s % 60); }

static lv_obj_t *round_button(lv_obj_t *parent, int size, const char *sym, bool filled)
{
    lv_obj_t *b = box(parent);
    lv_obj_set_clickable(b, true);
    lv_obj_set_size(b, size, size);
    lv_obj_set_style_radius(b, LV_RADIUS_CIRCLE, 0);
    if (filled) {
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(C_GREEN), 0);
        lv_obj_set_style_bg_grad_color(b, lv_color_hex(0x2E9A47), 0);
        lv_obj_set_style_bg_grad_dir(b, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_color(b, lv_color_hex(0x9BEFA9), 0);
        lv_obj_set_style_border_width(b, 1, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(0x3AA352), LV_STATE_PRESSED);
    }
    lv_obj_t *l = label(b, size >= 40 ? &noto_b22 : &noto_b16, filled ? 0x0C1A10 : C_TEXT, sym);
    lv_obj_center(l);
    return b;
}

static void set_button_symbol(lv_obj_t *b, const char *sym) { lv_label_set_text(lv_obj_get_child(b, 0), sym); }

/* ---------------------------------------------------------------- acciones */
static void on_play_song(lv_event_t *e)
{
    uint32_t v = (uint32_t)(uintptr_t)lv_event_get_user_data(e);
    player_play(v & 0xFFFF, (queue_src_t)(v >> 16));
    ui_refresh();
}
static void on_toggle(lv_event_t *e) { (void)e; player_toggle(); ui_refresh(); }
static void on_next(lv_event_t *e) { (void)e; player_next(); ui_refresh(); }
static void on_prev(lv_event_t *e) { (void)e; player_prev(); ui_refresh(); }
static void on_shuffle(lv_event_t *e) { (void)e; player_set_shuffle(!player_get()->shuffle); ui_refresh(); }
static void on_repeat(lv_event_t *e) { (void)e; player_cycle_repeat(); ui_refresh(); }
static void on_open_album(lv_event_t *e) { ui_open_album((int)(intptr_t)lv_event_get_user_data(e)); }
static void on_back(lv_event_t *e) { (void)e; cur_album = -1; build_content(); }
static void on_tab(lv_event_t *e) { ui_goto((ui_tab_t)(intptr_t)lv_event_get_user_data(e)); }
static void on_open_np(lv_event_t *e) { (void)e; ui_show_now_playing(true); }
static void on_close_np(lv_event_t *e) { (void)e; ui_show_now_playing(false); }
static void on_fav(lv_event_t *e)
{
    int s = (int)(intptr_t)lv_event_get_user_data(e);
    lib_set_fav(s, !lib_is_fav(s));
    lv_obj_t *t = lv_event_get_target_obj(e);
    lv_obj_t *l = lv_obj_get_child(t, 0);
    lv_label_set_text(l, lib_is_fav(s) ? "\xE2\x99\xA5" : "\xE2\x99\xA1");
    lv_obj_set_style_text_color(l, lv_color_hex(lib_is_fav(s) ? C_HEART : C_TEXT2), 0);
    if (cur_tab == TAB_FAVS && cur_album < 0) build_content();
    np_refresh(true);
}
static void on_lib_view(lv_event_t *e) { lib_view = (int)(intptr_t)lv_event_get_user_data(e); build_content(); }
static void on_bt_scan(lv_event_t *e) { (void)e; bt_scan(); build_content(); }
static void on_bt_connect(lv_event_t *e) { bt_connect((int)(intptr_t)lv_event_get_user_data(e)); build_content(); ui_refresh(); }
static void on_bt_disconnect(lv_event_t *e) { (void)e; bt_disconnect(); build_content(); ui_refresh(); }
static void on_np_seek(lv_event_t *e)
{
    player_seek((uint16_t)lv_slider_get_value(lv_event_get_target_obj(e)));
    np_refresh(false);
}

/* ---------------------------------------------------------------- piezas de las listas */
static lv_obj_t *section_title(lv_obj_t *parent, const char *txt)
{
    lv_obj_t *l = label(parent, &noto_b16, C_TEXT, txt);
    lv_obj_set_style_pad_top(l, 6, 0);
    return l;
}

static lv_obj_t *heart_button(lv_obj_t *parent, int song, const lv_font_t *font)
{
    lv_obj_t *b = box(parent);
    lv_obj_set_clickable(b, true);
    lv_obj_set_size(b, 30, 30);
    lv_obj_set_ext_click_area(b, 6);
    bool f = lib_is_fav(song);
    lv_obj_t *l = label(b, font, f ? C_HEART : C_TEXT2, f ? "\xE2\x99\xA5" : "\xE2\x99\xA1");
    lv_obj_center(l);
    lv_obj_add_event_cb(b, on_fav, LV_EVENT_CLICKED, (void *)(intptr_t)song);
    return b;
}

/* fila: portada + titulo + subtitulo (+ corazon si es una cancion) */
static lv_obj_t *row(lv_obj_t *parent, int album, const char *title, const char *sub, int song, bool playing)
{
    lv_obj_t *r = box(parent);
    lv_obj_set_clickable(r, true);
    lv_obj_set_size(r, LV_PCT(100), 48);
    lv_obj_set_style_radius(r, 4, 0);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x262B30), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_obj_t *c = cover(r, album, 40);
    lv_obj_align(c, LV_ALIGN_LEFT_MID, 2, 0);
    int text_w = song >= 0 ? 150 : 180;
    lv_obj_t *t = label(r, &noto_b16, playing ? C_GREEN : C_TEXT, title);
    dots(t, text_w, 1);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 50, 5);
    lv_obj_t *s = label(r, &noto_12, C_TEXT2, sub);
    dots(s, text_w, 1);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 50, 26);
    if (song >= 0) {
        lv_obj_t *hb = heart_button(r, song, &noto_b16);
        lv_obj_align(hb, LV_ALIGN_RIGHT_MID, 0, 0);
    }
    return r;
}

/* Lista virtual: las filas se crean solo para lo que se ve. Hay VK huecos fijos dentro de un contenedor tan alto
 * como la lista entera; al desplazarse, cada hueco que sale de la vista se vacia y se rellena con la fila que
 * entra (fila i -> hueco i % VK). Asi la memoria de LVGL no depende del numero de canciones (antes se agotaba
 * con un album de 79). */
#define VK 14
static struct {
    lv_obj_t *col, *holder;
    int n, h;
    int idx[VK];
    lv_obj_t *slot[VK];
    void (*build)(lv_obj_t *slot, int i);
} vl;
static int16_t vidx[1000];                             /* indice de la fila -> cancion/lista, cuando hace falta */

static void vl_update(void)
{
    if (!vl.holder) return;
    lv_area_t ca, ha;
    lv_obj_get_coords(vl.col, &ca);
    lv_obj_get_coords(vl.holder, &ha);
    int first = (ca.y1 - ha.y1) / vl.h - 2;
    if (first < 0) first = 0;
    for (int i = first; i < first + VK; i++) {
        int s = i % VK;
        if (vl.idx[s] == i) continue;
        lv_obj_t *sl = vl.slot[s];
        lv_obj_clean(sl);
        vl.idx[s] = i;
        if (i >= vl.n) { lv_obj_set_hidden(sl, true); continue; }
        lv_obj_set_hidden(sl, false);
        lv_obj_set_y(sl, i * vl.h);
        vl.build(sl, i);
    }
}
static void vl_scroll_cb(lv_event_t *e) { (void)e; vl_update(); }

static void vlist(lv_obj_t *col, int n, int h, void (*build)(lv_obj_t *, int))
{
    vl.col = col; vl.n = n; vl.h = h; vl.build = build;
    vl.holder = box(col);
    lv_obj_set_size(vl.holder, LV_PCT(100), n * h);
    for (int s = 0; s < VK; s++) {
        vl.slot[s] = box(vl.holder);
        lv_obj_set_size(vl.slot[s], LV_PCT(100), h);
        lv_obj_set_hidden(vl.slot[s], true);
        vl.idx[s] = -1;
    }
    lv_obj_add_event_cb(col, vl_scroll_cb, LV_EVENT_SCROLL, NULL);
    lv_obj_update_layout(col);
    vl_update();
}

static const char *n_songs_txt(char *b, int n, const char *pre)
{
    lv_snprintf(b, 48, "%s%d %s", pre, n, n == 1 ? "canci\xC3\xB3n" : "canciones");
    return b;
}

static lv_obj_t *scroll_column(void)
{
    lv_obj_t *col = box(content);
    lv_obj_set_scrollable(col, true);
    lv_obj_set_scrollbar_mode(col, LV_SCROLLBAR_MODE_ACTIVE);
    lv_obj_set_size(col, W, LV_PCT(100));
    lv_obj_set_flex_flow(col, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_hor(col, 8, 0);
    lv_obj_set_style_pad_ver(col, 6, 0);
    lv_obj_set_style_pad_row(col, 4, 0);
    return col;
}

/* ---------------------------------------------------------------- pestanas */
static void build_home(void)
{
    lv_obj_t *col = scroll_column();
    lv_obj_t *hi = label(col, &noto_b22, C_TEXT, "\xC2\xA1Hola, \xC3\x9Arsula!");
    lv_obj_set_style_pad_top(hi, 2, 0);

    /* "escuchado hace poco": 6 losetas de 2 en 2 */
    lv_obj_t *grid = box(col);
    lv_obj_set_size(grid, LV_PCT(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(grid, LV_FLEX_FLOW_ROW_WRAP);
    lv_obj_set_style_pad_row(grid, 6, 0);
    lv_obj_set_style_pad_column(grid, 6, 0);
    for (int k = 0; k < 6; k++) {
        int a = lib_recent_album(k);
        if (a < 0) break;
        lv_obj_t *t = box(grid);
        lv_obj_set_clickable(t, true);
        lv_obj_set_size(t, 109, 36);
        card_style(t, 4);
        lv_obj_t *c = cover(t, a, 30);
        lv_obj_align(c, LV_ALIGN_LEFT_MID, 0, 0);
        lv_obj_t *l = label(t, &noto_12, C_TEXT, lib_album(a)->title);
        dots(l, 74, 2);
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 33, 0);
        lv_obj_add_event_cb(t, on_open_album, LV_EVENT_CLICKED, (void *)(intptr_t)a);
    }

    section_title(col, "Tus listas");
    lv_obj_t *strip = box(col);
    lv_obj_set_scrollable(strip, true);
    lv_obj_set_scroll_dir(strip, LV_DIR_HOR);
    lv_obj_set_scrollbar_mode(strip, LV_SCROLLBAR_MODE_OFF);
    lv_obj_set_size(strip, LV_PCT(100), 120);
    lv_obj_set_flex_flow(strip, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(strip, 8, 0);
    for (int a = 0; a < lib_album_count(); a++) {
        if (a >= 30) break;                            /* la tira no es virtual: las demas, en Biblioteca */
        lv_obj_t *it = box(strip);
        lv_obj_set_clickable(it, true);
        lv_obj_set_size(it, 88, 120);
        lv_obj_t *c = cover(it, a, 88);
        lv_obj_align(c, LV_ALIGN_TOP_LEFT, 0, 0);
        lv_obj_t *l = label(it, &noto_12, C_TEXT, lib_album(a)->title);
        dots(l, 88, 1);
        lv_obj_align(l, LV_ALIGN_TOP_LEFT, 0, 91);
        char nb[48];
        lv_obj_t *s = label(it, &noto_12, C_TEXT2, n_songs_txt(nb, lib_album(a)->n_songs, ""));
        dots(s, 88, 1);
        lv_obj_align(s, LV_ALIGN_TOP_LEFT, 0, 105);
        lv_obj_add_event_cb(it, on_open_album, LV_EVENT_CLICKED, (void *)(intptr_t)a);
    }
}

static int vl_album;
static void album_song_row(lv_obj_t *slot, int i)
{
    const album_t *al = lib_album(vl_album);
    const player_t *p = player_get();
    char b[16];
    int sidx = al->first_song + i;
    const song_t *so = lib_song(sidx);
    bool cur = p->song == sidx;
    lv_obj_t *r = box(slot);
    lv_obj_set_clickable(r, true);
    lv_obj_set_size(r, LV_PCT(100), 36);
    lv_obj_set_style_bg_color(r, lv_color_hex(0x262B30), LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(r, LV_OPA_COVER, LV_STATE_PRESSED);
    lv_snprintf(b, sizeof b, "%d", i + 1);
    lv_obj_t *n = label(r, &noto_12, cur ? C_GREEN : C_TEXT2, cur ? (p->playing ? LV_SYMBOL_VOLUME_MAX : LV_SYMBOL_PAUSE) : b);
    lv_obj_align(n, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_t *tl = label(r, &noto_14, cur ? C_GREEN : C_TEXT, so->title);
    dots(tl, 136, 1);
    lv_obj_align(tl, LV_ALIGN_LEFT_MID, 22, 0);
    fmt_time(b, so->dur_s);
    lv_obj_t *d = label(r, &noto_12, C_TEXT2, b);
    lv_obj_align(d, LV_ALIGN_RIGHT_MID, -32, 0);
    lv_obj_t *hb = heart_button(r, sidx, &noto_b16);
    lv_obj_align(hb, LV_ALIGN_RIGHT_MID, 0, 0);
    lv_obj_add_event_cb(r, on_play_song, LV_EVENT_CLICKED, (void *)(uintptr_t)(sidx | (QUEUE_ALBUM << 16)));
}

static void build_album(int a)
{
    const album_t *al = lib_album(a);
    lv_obj_t *col = scroll_column();
    lv_obj_t *back = label(col, &noto_b16, C_TEXT2, LV_SYMBOL_LEFT "  Atr\xC3\xA1s");
    lv_obj_set_clickable(back, true);
    lv_obj_set_ext_click_area(back, 8);
    lv_obj_add_event_cb(back, on_back, LV_EVENT_CLICKED, NULL);

    lv_obj_t *head = box(col);
    lv_obj_set_size(head, LV_PCT(100), 104);
    lv_obj_t *c = cover(head, a, 100);
    lv_obj_align(c, LV_ALIGN_LEFT_MID, 0, 0);
    lv_obj_t *t = label(head, &noto_b16, C_TEXT, al->title);
    dots(t, 112, 2);
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 110, 0);
    char b[48];
    n_songs_txt(b, al->n_songs, "Lista\n");
    lv_obj_t *s = label(head, &noto_12, C_TEXT2, b);
    lv_obj_set_width(s, 112);
    lv_obj_align_to(s, t, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 2);
    lv_obj_t *pb = round_button(head, 40, LV_SYMBOL_PLAY, true);
    lv_obj_align(pb, LV_ALIGN_BOTTOM_RIGHT, -2, 0);
    lv_obj_add_event_cb(pb, on_play_song, LV_EVENT_CLICKED, (void *)(uintptr_t)(al->first_song | (QUEUE_ALBUM << 16)));

    vl_album = a;
    vlist(col, al->n_songs, 40, album_song_row);
}

static lv_obj_t *chip(lv_obj_t *parent, const char *txt, bool on, int view)
{
    lv_obj_t *c = box(parent);
    lv_obj_set_clickable(c, true);
    lv_obj_set_size(c, LV_SIZE_CONTENT, 26);
    lv_obj_set_style_pad_hor(c, 10, 0);
    lv_obj_set_style_radius(c, 13, 0);
    lv_obj_set_style_bg_opa(c, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(c, lv_color_hex(on ? C_GREEN : 0x2A3035), 0);
    lv_obj_set_style_border_color(c, lv_color_hex(on ? 0x9BEFA9 : C_EDGE), 0);
    lv_obj_set_style_border_width(c, 1, 0);
    lv_obj_t *l = label(c, &noto_12, on ? 0x0C1A10 : C_TEXT, txt);
    lv_obj_center(l);
    lv_obj_add_event_cb(c, on_lib_view, LV_EVENT_CLICKED, (void *)(intptr_t)view);
    return c;
}

static void list_row(lv_obj_t *slot, int a)
{
    const player_t *p = player_get();
    char b[48];
    lv_obj_t *r = row(slot, a, lib_album(a)->title, n_songs_txt(b, lib_album(a)->n_songs, "Lista \xE2\x80\xA2 "), -1,
                      p->song >= 0 && lib_song(p->song)->album == a);
    lv_obj_add_event_cb(r, on_open_album, LV_EVENT_CLICKED, (void *)(intptr_t)a);
}
static void artist_row(lv_obj_t *slot, int i)
{
    int a = vidx[i], n = 0;
    char b[48];
    for (int k = 0; k < lib_album_count(); k++) n += !strcmp(lib_album(k)->artist, lib_album(a)->artist);
    lv_snprintf(b, sizeof b, "Artista \xE2\x80\xA2 %d %s", n, n == 1 ? "lista" : "listas");
    lv_obj_t *r = row(slot, a, lib_album(a)->artist[0] ? lib_album(a)->artist : "Sin artista", b, -1, false);
    lv_obj_set_style_radius(lv_obj_get_child(r, 0), LV_RADIUS_CIRCLE, 0);   /* artistas: foto redonda */
    lv_obj_add_event_cb(r, on_open_album, LV_EVENT_CLICKED, (void *)(intptr_t)a);
}
static void song_row(lv_obj_t *slot, int s, queue_src_t q)
{
    const song_t *so = lib_song(s);
    lv_obj_t *r = row(slot, so->album, so->title, lib_album(so->album)->title, s, player_get()->song == s);
    lv_obj_add_event_cb(r, on_play_song, LV_EVENT_CLICKED, (void *)(uintptr_t)(s | (q << 16)));
}
static void all_song_row(lv_obj_t *slot, int s) { song_row(slot, s, QUEUE_ALL); }
static void fav_row(lv_obj_t *slot, int i) { song_row(slot, vidx[i], QUEUE_FAVS); }

static void build_library(void)
{
    lv_obj_t *col = scroll_column();
    label(col, &noto_b22, C_TEXT, "Tu biblioteca");
    lv_obj_t *chips = box(col);
    lv_obj_set_size(chips, LV_PCT(100), 30);
    lv_obj_set_flex_flow(chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(chips, 6, 0);
    chip(chips, "Listas", lib_view == 0, 0);
    chip(chips, "Artistas", lib_view == 1, 1);
    chip(chips, "Canciones", lib_view == 2, 2);
    if (lib_view == 0) vlist(col, lib_album_count(), 52, list_row);
    else if (lib_view == 1) {                          /* un artista = su primera lista; sin duplicados */
        int n = 0;
        for (int a = 0; a < lib_album_count(); a++) {
            int dup = 0;
            for (int k = 0; k < a; k++) dup |= !strcmp(lib_album(k)->artist, lib_album(a)->artist);
            if (!dup) vidx[n++] = a;
        }
        vlist(col, n, 52, artist_row);
    } else vlist(col, lib_song_count(), 52, all_song_row);
}

static void build_favs(void)
{
    lv_obj_t *col = scroll_column();
    int n = 0;
    for (int s = 0; s < lib_song_count(); s++) n += lib_is_fav(s);
    lv_obj_t *head = box(col);
    lv_obj_set_size(head, LV_PCT(100), 70);
    lv_obj_set_style_radius(head, 6, 0);
    lv_obj_set_style_bg_opa(head, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(head, lv_color_hex(0x2F8C45), 0);
    lv_obj_set_style_bg_grad_color(head, lv_color_hex(0x123320), 0);
    lv_obj_set_style_bg_grad_dir(head, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_border_color(head, lv_color_hex(0x6FD487), 0);
    lv_obj_set_style_border_width(head, 1, 0);
    rivet(head, LV_ALIGN_TOP_LEFT, 4, 4); rivet(head, LV_ALIGN_TOP_RIGHT, -4, 4);
    rivet(head, LV_ALIGN_BOTTOM_LEFT, 4, -4); rivet(head, LV_ALIGN_BOTTOM_RIGHT, -4, -4);
    lv_obj_t *hrt = label(head, &noto_b22, 0xFFFFFF, "\xE2\x99\xA5");
    lv_obj_align(hrt, LV_ALIGN_LEFT_MID, 14, 0);
    lv_obj_t *t = label(head, &noto_b22, 0xFFFFFF, "Favoritos");
    lv_obj_align(t, LV_ALIGN_TOP_LEFT, 44, 10);
    char b[40];
    lv_snprintf(b, sizeof b, "%d %s", n, n == 1 ? "canci\xC3\xB3n" : "canciones");
    lv_obj_t *s = label(head, &noto_12, 0xCFEFD6, b);
    lv_obj_align(s, LV_ALIGN_TOP_LEFT, 46, 40);
    if (n) {
        int first = -1;
        for (int k = 0; k < lib_song_count() && first < 0; k++) if (lib_is_fav(k)) first = k;
        lv_obj_t *pb = round_button(head, 40, LV_SYMBOL_PLAY, true);
        lv_obj_align(pb, LV_ALIGN_RIGHT_MID, -14, 0);
        lv_obj_add_event_cb(pb, on_play_song, LV_EVENT_CLICKED, (void *)(uintptr_t)(first | (QUEUE_FAVS << 16)));
    }
    int nf = 0;
    for (int k = 0; k < lib_song_count() && nf < (int)(sizeof vidx / sizeof vidx[0]); k++) if (lib_is_fav(k)) vidx[nf++] = k;
    vlist(col, nf, 52, fav_row);
    if (!n) {
        lv_obj_t *e = label(col, &noto_14, C_TEXT2, "Pulsa \xE2\x99\xA1 en una canci\xC3\xB3n para guardarla aqu\xC3\xAD.");
        lv_label_set_long_mode(e, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_width(e, LV_PCT(100));
    }
}

static void signal_bars(lv_obj_t *parent, int rssi)
{
    int lvl = rssi > -60 ? 4 : rssi > -70 ? 3 : rssi > -80 ? 2 : 1;
    lv_obj_t *g = box(parent);
    lv_obj_set_size(g, 18, 14);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = box(g);
        lv_obj_set_size(b, 3, 4 + 3 * i);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(i < lvl ? C_GREEN : 0x3A4148), 0);
        lv_obj_align(b, LV_ALIGN_BOTTOM_LEFT, i * 5, 0);
    }
    lv_obj_align(g, LV_ALIGN_RIGHT_MID, -6, 0);
}

/* altavoz + barra de volumen; devuelve la barra */
static void on_volume(lv_event_t *e) { player_set_volume(lv_slider_get_value(lv_event_get_target_obj(e))); }
static lv_obj_t *volume_row(lv_obj_t *parent, int w)
{
    lv_obj_t *row = box(parent);
    lv_obj_set_size(row, w, 20);
    lv_obj_t *ic = label(row, &sym_14, C_TEXT2, LV_SYMBOL_VOLUME_MAX);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 2, 0);
    lv_obj_t *sl = lv_slider_create(row);
    lv_obj_set_size(sl, LV_PCT(82), 4);
    lv_obj_align(sl, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_slider_set_range(sl, 0, 100);
    lv_slider_set_value(sl, player_get()->volume, LV_ANIM_OFF);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0x3A4148), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(C_GREEN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(0xE8ECEF), LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 4, LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 10);
    lv_obj_add_event_cb(sl, on_volume, LV_EVENT_VALUE_CHANGED, NULL);
    return sl;
}

static uint32_t bt_rev_shown;
static void build_bt(void)
{
    lv_obj_t *col = scroll_column();
    label(col, &noto_b22, C_TEXT, "Cascos");
    bt_state_t st = bt_state();

    lv_obj_t *cardo = box(col);
    lv_obj_set_size(cardo, LV_PCT(100), 64);
    card_style(cardo, 6);
    rivet(cardo, LV_ALIGN_TOP_LEFT, 4, 4); rivet(cardo, LV_ALIGN_TOP_RIGHT, -4, 4);
    rivet(cardo, LV_ALIGN_BOTTOM_LEFT, 4, -4); rivet(cardo, LV_ALIGN_BOTTOM_RIGHT, -4, -4);
    lv_obj_t *ic = label(cardo, &noto_b22, st == BT_CONNECTED ? C_GREEN : C_TEXT2, LV_SYMBOL_BLUETOOTH);
    lv_obj_align(ic, LV_ALIGN_LEFT_MID, 16, 0);
    bt_rev_shown = bt_revision();
    const char *who = bt_connected_name();
    const char *t1 = st == BT_CONNECTED ? who : st == BT_CONNECTING ? "Conectando\xE2\x80\xA6" :
                     st == BT_SCANNING ? "Buscando cascos\xE2\x80\xA6" : st == BT_UNAVAILABLE ? "Sin Bluetooth" : "Sin cascos";
    const char *t2 = st == BT_CONNECTED ? "Conectados" : st == BT_CONNECTING ? who : st == BT_SCANNING ? "Ponlos a emparejar" :
                     st == BT_UNAVAILABLE ? "El chip Bluetooth no responde" : "Pulsa Buscar";
    if (!t1) t1 = "";
    if (!t2) t2 = "";
    lv_obj_t *l1 = label(cardo, &noto_b16, C_TEXT, t1);
    dots(l1, 120, 1);
    lv_obj_align(l1, LV_ALIGN_TOP_LEFT, 44, 12);
    lv_obj_t *l2 = label(cardo, &noto_12, st == BT_CONNECTED ? C_GREEN : C_TEXT2, t2);
    lv_obj_align(l2, LV_ALIGN_TOP_LEFT, 44, 34);
    lv_obj_t *btn = box(cardo);
    lv_obj_set_clickable(btn, true);
    lv_obj_set_size(btn, 58, 28);
    lv_obj_set_style_radius(btn, 14, 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    bool connected = st == BT_CONNECTED;
    lv_obj_set_style_bg_color(btn, lv_color_hex(connected ? 0x3A4148 : C_GREEN), 0);
    lv_obj_t *bl = label(btn, &noto_12, connected ? C_TEXT : 0x0C1A10, connected ? "Quitar" : "Buscar");
    lv_obj_center(bl);
    lv_obj_align(btn, LV_ALIGN_RIGHT_MID, -10, 0);
    lv_obj_add_event_cb(btn, connected ? on_bt_disconnect : on_bt_scan, LV_EVENT_CLICKED, NULL);

    if (connected) {
        section_title(col, "Volumen");
        bt_vol = volume_row(col, LV_PCT(100));
    }
    if (bt_dev_count()) section_title(col, st == BT_SCANNING ? "Encontrados" : "Cascos cerca");
    for (int i = 0; i < bt_dev_count(); i++) {
        const bt_dev_t *d = bt_dev(i);
        lv_obj_t *r = box(col);
        lv_obj_set_clickable(r, true);
        lv_obj_set_size(r, LV_PCT(100), 40);
        card_style(r, 4);
        lv_obj_t *i1 = label(r, &noto_b16, d->known ? C_GREEN : C_TEXT2, d->known ? "\xE2\x98\x85" : LV_SYMBOL_AUDIO);
        (void)i1;
        lv_obj_set_style_text_font(i1, d->known ? &noto_b16 : &sym_14, 0);
        lv_obj_align(i1, LV_ALIGN_LEFT_MID, 10, 0);
        lv_obj_t *n = label(r, &noto_14, C_TEXT, d->name);
        dots(n, 150, 1);
        lv_obj_align(n, LV_ALIGN_LEFT_MID, 34, 0);
        if (d->has_rssi) signal_bars(r, d->rssi);
        lv_obj_add_event_cb(r, on_bt_connect, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    if (st != BT_CONNECTED) {
        lv_obj_t *h = label(col, &noto_12, C_TEXT2,
            "Para emparejar: enciende los cascos y mant\xC3\xA9n pulsado su bot\xC3\xB3n hasta que la luz parpadee.");
        lv_label_set_long_mode(h, LV_LABEL_LONG_MODE_WRAP);
        lv_obj_set_width(h, LV_PCT(100));
        lv_obj_set_style_pad_top(h, 6, 0);
    }
}

static void build_content(void)
{
    static int last_key = -1;
    int key = cur_album >= 0 ? 100000 + cur_album : (int)cur_tab * 10 + lib_view;
    lv_obj_t *old = lv_obj_get_child(content, 0);
    int keep = (key == last_key && old) ? lv_obj_get_scroll_y(old) : 0;
    last_key = key;
    vl.holder = NULL;
    bt_vol = NULL;
    lv_obj_clean(content);
    if (cur_album >= 0) build_album(cur_album);
    else switch (cur_tab) {
    case TAB_HOME: build_home(); break;
    case TAB_LIBRARY: build_library(); break;
    case TAB_FAVS: build_favs(); break;
    case TAB_BT: build_bt(); break;
    }
    lv_obj_t *col = lv_obj_get_child(content, 0);
    if (keep && col) { lv_obj_update_layout(col); lv_obj_scroll_to_y(col, keep, LV_ANIM_OFF); vl_update(); }
    for (int i = 0; i < 4; i++) {
        bool on = (int)cur_tab == i;
        lv_obj_t *ic = lv_obj_get_child(nav_btn[i], 0), *tx = lv_obj_get_child(nav_btn[i], 1), *bar = lv_obj_get_child(nav_btn[i], 2);
        lv_obj_set_style_text_color(ic, lv_color_hex(on ? C_GREEN : C_TEXT2), 0);
        lv_obj_set_style_text_color(tx, lv_color_hex(on ? C_TEXT : C_TEXT2), 0);
        if (on) lv_obj_set_hidden(bar, false); else lv_obj_set_hidden(bar, true);
    }
}

/* ---------------------------------------------------------------- barra de estado, mini y pestanas */
static void build_status(void)
{
    lv_obj_t *sb = box(scr);
    lv_obj_set_size(sb, W, STATUS_H);
    metal_plate(sb, false);
    status_bt = label(sb, &noto_12, C_TEXT2, "");
    dots(status_bt, 150, 1);
    lv_obj_align(status_bt, LV_ALIGN_LEFT_MID, 8, 0);
    status_bat = label(sb, &noto_12, C_TEXT, "");
    lv_obj_align(status_bat, LV_ALIGN_RIGHT_MID, -8, 0);
}

static void build_mini(void)
{
    mini = box(scr);
    lv_obj_set_clickable(mini, true);
    lv_obj_set_size(mini, W - 8, MINI_H - 4);
    lv_obj_align(mini, LV_ALIGN_BOTTOM_MID, 0, -NAV_H - 2);
    card_style(mini, 6);
    lv_obj_set_style_bg_color(mini, lv_color_hex(0x2B3238), 0);
    lv_obj_set_style_bg_grad_color(mini, lv_color_hex(0x1D2226), 0);
    lv_obj_add_event_cb(mini, on_open_np, LV_EVENT_CLICKED, NULL);
    mini_title = label(mini, &noto_b16, C_TEXT, "");
    dots(mini_title, 136, 1);
    lv_obj_align(mini_title, LV_ALIGN_TOP_LEFT, 44, 2);
    mini_artist = label(mini, &noto_12, C_TEXT2, "");
    dots(mini_artist, 136, 1);
    lv_obj_align(mini_artist, LV_ALIGN_TOP_LEFT, 44, 21);
    mini_play = round_button(mini, 32, LV_SYMBOL_PLAY, false);
    lv_obj_align(mini_play, LV_ALIGN_RIGHT_MID, -4, -1);
    lv_obj_set_ext_click_area(mini_play, 6);
    lv_obj_add_event_cb(mini_play, on_toggle, LV_EVENT_CLICKED, NULL);
    mini_bar = lv_bar_create(mini);
    lv_obj_set_size(mini_bar, W - 24, 2);
    lv_obj_align(mini_bar, LV_ALIGN_BOTTOM_MID, 0, -1);
    lv_obj_set_style_radius(mini_bar, 0, LV_PART_MAIN);
    lv_obj_set_style_radius(mini_bar, 0, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(mini_bar, lv_color_hex(0x3A4148), LV_PART_MAIN);
    lv_obj_set_style_bg_color(mini_bar, lv_color_hex(C_GREEN), LV_PART_INDICATOR);
}

static void build_nav(void)
{
    static const char *icons[4] = { LV_SYMBOL_HOME, LV_SYMBOL_LIST, "\xE2\x99\xA5", LV_SYMBOL_BLUETOOTH };
    static const char *names[4] = { "Inicio", "Biblioteca", "Favoritos", "Cascos" };
    nav = box(scr);
    lv_obj_set_size(nav, W, NAV_H);
    lv_obj_align(nav, LV_ALIGN_BOTTOM_MID, 0, 0);
    metal_plate(nav, true);
    rivet(nav, LV_ALIGN_TOP_LEFT, 3, 4); rivet(nav, LV_ALIGN_TOP_RIGHT, -3, 4);
    rivet(nav, LV_ALIGN_BOTTOM_LEFT, 3, -4); rivet(nav, LV_ALIGN_BOTTOM_RIGHT, -3, -4);
    for (int i = 0; i < 4; i++) {
        lv_obj_t *b = box(nav);
        lv_obj_set_clickable(b, true);
        lv_obj_set_size(b, 59, NAV_H);
        lv_obj_set_pos(b, 2 + i * 59, 0);
        lv_obj_t *ic = label(b, i == 2 ? &noto_b16 : &sym_16, C_TEXT2, icons[i]);
        lv_obj_align(ic, LV_ALIGN_TOP_MID, 0, 6);
        lv_obj_t *tx = label(b, &noto_12, C_TEXT2, names[i]);
        lv_obj_align(tx, LV_ALIGN_TOP_MID, 0, 26);
        lv_obj_t *bar = box(b);
        lv_obj_set_size(bar, 24, 2);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(C_GREEN), 0);
        lv_obj_align(bar, LV_ALIGN_TOP_MID, 0, 1);
        lv_obj_add_event_cb(b, on_tab, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        nav_btn[i] = b;
    }
}

/* ---------------------------------------------------------------- Reproduciendo */
static void build_now_playing(void)
{
    np = box(scr);
    lv_obj_set_size(np, W, H);
    lv_obj_set_style_bg_opa(np, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(np, lv_color_hex(0x203A2A), 0);
    lv_obj_set_style_bg_grad_color(np, lv_color_hex(C_BG_BOT), 0);
    lv_obj_set_style_bg_grad_dir(np, LV_GRAD_DIR_VER, 0);
    lv_obj_set_hidden(np, true);
    lv_obj_set_clickable(np, true);       /* que no pase el toque a lo de debajo */

    lv_obj_t *down = label(np, &sym_16, C_TEXT, LV_SYMBOL_DOWN);
    lv_obj_set_clickable(down, true);
    lv_obj_set_ext_click_area(down, 12);
    lv_obj_align(down, LV_ALIGN_TOP_LEFT, 12, 10);
    lv_obj_add_event_cb(down, on_close_np, LV_EVENT_CLICKED, NULL);
    lv_obj_t *cap = label(np, &noto_12, C_TEXT2, "REPRODUCIENDO");
    lv_obj_set_style_text_letter_space(cap, 1, 0);
    lv_obj_align(cap, LV_ALIGN_TOP_MID, 0, 4);
    np_album = label(np, &noto_12, C_TEXT, "");
    dots(np_album, 160, 1);
    lv_obj_set_style_text_align(np_album, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(np_album, LV_ALIGN_TOP_MID, 0, 18);

    np_cover = box(np);                                /* se rellena en np_refresh */
    lv_obj_set_size(np_cover, 130, 130);
    lv_obj_align(np_cover, LV_ALIGN_TOP_MID, 0, 38);
    lv_obj_set_style_radius(np_cover, 6, 0);

    np_title = label(np, &noto_b22, C_TEXT, "");
    lv_label_set_long_mode(np_title, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_set_width(np_title, 180);
    lv_obj_align(np_title, LV_ALIGN_TOP_LEFT, 14, 172);
    np_artist = label(np, &noto_14, C_TEXT2, "");
    dots(np_artist, 180, 1);
    lv_obj_align(np_artist, LV_ALIGN_TOP_LEFT, 14, 198);
    np_heart = box(np);
    lv_obj_set_size(np_heart, 34, 34);
    lv_obj_align(np_heart, LV_ALIGN_TOP_RIGHT, -8, 176);

    np_slider = lv_slider_create(np);
    lv_obj_set_size(np_slider, 212, 4);
    lv_obj_align(np_slider, LV_ALIGN_TOP_MID, 0, 226);
    lv_obj_set_style_bg_color(np_slider, lv_color_hex(0x3A4148), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(np_slider, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_bg_color(np_slider, lv_color_hex(C_GREEN), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(np_slider, lv_color_hex(0xE8ECEF), LV_PART_KNOB);
    lv_obj_set_style_pad_all(np_slider, 4, LV_PART_KNOB);
    lv_obj_set_ext_click_area(np_slider, 10);
    lv_obj_add_event_cb(np_slider, on_np_seek, LV_EVENT_RELEASED, NULL);
    np_pos = label(np, &noto_12, C_TEXT2, "0:00");
    lv_obj_align(np_pos, LV_ALIGN_TOP_LEFT, 14, 233);
    np_dur = label(np, &noto_12, C_TEXT2, "0:00");
    lv_obj_align(np_dur, LV_ALIGN_TOP_RIGHT, -14, 233);
    np_vol = volume_row(np, 216);
    lv_obj_align(lv_obj_get_parent(np_vol), LV_ALIGN_TOP_MID, 0, 249);

    np_shuffle = round_button(np, 34, LV_SYMBOL_SHUFFLE, false);
    lv_obj_align(np_shuffle, LV_ALIGN_BOTTOM_LEFT, 8, -8);
    lv_obj_add_event_cb(np_shuffle, on_shuffle, LV_EVENT_CLICKED, NULL);
    lv_obj_t *prev = round_button(np, 38, LV_SYMBOL_PREV, false);
    lv_obj_align(prev, LV_ALIGN_BOTTOM_MID, -56, -6);
    lv_obj_add_event_cb(prev, on_prev, LV_EVENT_CLICKED, NULL);
    np_play = round_button(np, 48, LV_SYMBOL_PLAY, true);
    lv_obj_align(np_play, LV_ALIGN_BOTTOM_MID, 0, -2);
    lv_obj_add_event_cb(np_play, on_toggle, LV_EVENT_CLICKED, NULL);
    lv_obj_t *next = round_button(np, 38, LV_SYMBOL_NEXT, false);
    lv_obj_align(next, LV_ALIGN_BOTTOM_MID, 56, -6);
    lv_obj_add_event_cb(next, on_next, LV_EVENT_CLICKED, NULL);
    np_repeat = round_button(np, 34, LV_SYMBOL_LOOP, false);
    lv_obj_align(np_repeat, LV_ALIGN_BOTTOM_RIGHT, -8, -8);
    lv_obj_add_event_cb(np_repeat, on_repeat, LV_EVENT_CLICKED, NULL);
    np_bt = label(np, &noto_12, C_GREEN, "");
    lv_obj_align(np_bt, LV_ALIGN_TOP_RIGHT, -10, 4);
}

static void np_refresh(bool full)
{
    const player_t *p = player_get();
    if (p->song < 0 || !np) return;
    const song_t *s = lib_song(p->song);
    const album_t *a = lib_album(s->album);
    char b[24];
    if (full) {
        lv_obj_clean(np_cover);
        lv_obj_t *c = cover(np_cover, s->album, 130);
        lv_obj_center(c);
        lv_label_set_text(np_title, s->title);
        lv_label_set_text(np_artist, a->artist);
        lv_label_set_text(np_album, a->title);
        lv_obj_clean(np_heart);
        lv_obj_t *hb = heart_button(np_heart, p->song, &noto_b22);
        lv_obj_center(hb);
        lv_slider_set_range(np_slider, 0, s->dur_s);
        fmt_time(b, s->dur_s);
        lv_label_set_text(np_dur, b);
    }
    if (!lv_slider_is_dragged(np_slider)) lv_slider_set_value(np_slider, p->pos_s, LV_ANIM_OFF);
    fmt_time(b, p->pos_s);
    lv_label_set_text(np_pos, b);
    set_button_symbol(np_play, p->playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
    lv_obj_set_style_text_color(lv_obj_get_child(np_shuffle, 0), lv_color_hex(p->shuffle ? C_GREEN : C_TEXT), 0);
    lv_obj_set_style_text_color(lv_obj_get_child(np_repeat, 0), lv_color_hex(p->repeat ? C_GREEN : C_TEXT), 0);
    set_button_symbol(np_repeat, p->repeat == REPEAT_ONE ? LV_SYMBOL_LOOP "1" : LV_SYMBOL_LOOP);
    lv_label_set_text(np_bt, bt_state() == BT_CONNECTED ? LV_SYMBOL_BLUETOOTH : "");
}

/* ---------------------------------------------------------------- API */
void ui_init(void)                  /* se puede volver a llamar tras lv_obj_clean() si cambia la biblioteca */
{
    cur_album = -1; lib_view = 0; shown_song = -2;
    scr = lv_screen_active();
    lv_obj_set_scrollable(scr, false);
    lv_obj_set_style_bg_color(scr, lv_color_hex(C_BG_TOP), 0);
    lv_obj_set_style_bg_grad_color(scr, lv_color_hex(C_BG_BOT), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_text_font(scr, &noto_14, 0);
    content = box(scr);
    lv_obj_set_pos(content, 0, STATUS_H);
    lv_obj_set_size(content, W, H - STATUS_H - NAV_H);
    build_status();
    build_nav();
    build_mini();
    build_now_playing();
    cur_tab = TAB_HOME;
    build_content();
    ui_refresh();
}

void ui_refresh(void)
{
    const player_t *p = player_get();
    char b[48];
    bt_state_t st = bt_state();
    if (st == BT_CONNECTED) lv_snprintf(b, sizeof b, LV_SYMBOL_BLUETOOTH " %s", bt_connected_name());
    else lv_snprintf(b, sizeof b, LV_SYMBOL_BLUETOOTH " %s", st == BT_SCANNING ? "Buscando\xE2\x80\xA6" :
                     st == BT_CONNECTING ? "Conectando\xE2\x80\xA6" : st == BT_UNAVAILABLE ? "Sin Bluetooth" : "Sin cascos");
    if (np_vol && !lv_slider_is_dragged(np_vol)) lv_slider_set_value(np_vol, p->volume, LV_ANIM_OFF);   /* botones */
    if (bt_vol && !lv_slider_is_dragged(bt_vol)) lv_slider_set_value(bt_vol, p->volume, LV_ANIM_OFF);
    /* el Bluetooth cambia solo (aparecen cascos, se conecta, se corta): redibujar la pestana si se esta viendo */
    if (cur_tab == TAB_BT && cur_album < 0 && bt_revision() != bt_rev_shown) build_content();
    lv_label_set_text(status_bt, b);
    lv_obj_set_style_text_color(status_bt, lv_color_hex(st == BT_CONNECTED ? C_GREEN : C_TEXT2), 0);
    const char *bat = p->battery > 85 ? LV_SYMBOL_BATTERY_FULL : p->battery > 60 ? LV_SYMBOL_BATTERY_3 :
                      p->battery > 35 ? LV_SYMBOL_BATTERY_2 : p->battery > 12 ? LV_SYMBOL_BATTERY_1 : LV_SYMBOL_BATTERY_EMPTY;
    lv_snprintf(b, sizeof b, "%s%u%% %s", p->charging ? LV_SYMBOL_CHARGE " " : "", p->battery, bat);
    lv_label_set_text(status_bat, b);

    bool has = p->song >= 0;
    lv_obj_set_height(content, H - STATUS_H - NAV_H - (has ? MINI_H : 0));
    if (has) {
        lv_obj_set_hidden(mini, false);
        const song_t *s = lib_song(p->song);
        if (shown_song != p->song) {
            if (mini_cover) lv_obj_delete(mini_cover);
            mini_cover = cover(mini, s->album, 34);
            lv_obj_align(mini_cover, LV_ALIGN_LEFT_MID, 4, -1);
            lv_label_set_text(mini_title, s->title);
            lv_label_set_text(mini_artist, lib_album(s->album)->artist);
            lv_bar_set_range(mini_bar, 0, s->dur_s);
            np_refresh(true);
            if (cur_album >= 0 || cur_tab != TAB_BT) build_content();   /* marcar la cancion en verde */
            shown_song = p->song;
        }
        lv_bar_set_value(mini_bar, p->pos_s, LV_ANIM_OFF);
        set_button_symbol(mini_play, p->playing ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
        np_refresh(false);
    } else {
        lv_obj_set_hidden(mini, true);
    }
}

void ui_goto(ui_tab_t tab)
{
    cur_tab = tab;
    cur_album = -1;
    ui_show_now_playing(false);
    build_content();
}

void ui_open_album(int album)
{
    cur_album = album;
    build_content();
}

void ui_show_now_playing(bool show)
{
    if (show && player_get()->song < 0) return;
    if (show) { np_refresh(true); lv_obj_set_hidden(np, false); lv_obj_move_foreground(np); }
    else lv_obj_set_hidden(np, true);
}
