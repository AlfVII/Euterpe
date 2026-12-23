/* Euterpe - reproductor. Interfaz (firmware/gui/ui) en la pantalla real con el tactil, biblioteca real de la
 * microSD (library.c) y bateria real (power.c). La reproduccion y el Bluetooth aun son simulados (model_board.c).
 * Sigue teniendo el USB de siempre: dfu-util para grabarlo sin botones y /dev/ttyACM0 como puente al ESP32.
 * Ademas la microSD aparece como disco USB: en cuanto el ordenador la usa, el reproductor pasa a "modo disco"
 * (la interfaz deja de tocar la tarjeta) y al expulsarla o desenchufar vuelve a leer la musica. */
#include "board.h"
#include "lcd.h"
#include "touch.h"
#include "lvgl.h"
#include "ui/ui.h"
#include "model_board.h"
#include "library.h"
#include "power.h"
#include "diag.h"
#include "usb_msc.h"
#include "sd.h"

#define W 240
#define H 320
#define BUF_LINES 60
static uint16_t buf1[W * BUF_LINES], buf2[W * BUF_LINES];

static uint32_t tick(void) { return board_ms; }

static lv_display_t *disp;
static void flush_done(void) { lv_display_flush_ready(disp); }
static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)d;
    lcd_draw_async(a->x1, a->y1, a->x2, a->y2, (const uint16_t *)px, flush_done);
}

/* ---------------------------------------------------------------- pantalla y energia
 * - la pantalla se apaga sola tras SCREEN_OFF_MS sin tocarla ni pulsar botones (retroiluminacion + reposo del
 *   ST7789); con ella apagada no se dibuja nada y la CPU duerme entre interrupciones (WFI)
 * - tocar la pantalla o cualquier boton la enciende (ese primer toque no pulsa nada)
 * - boton de encendido: pulsacion corta = pantalla si/no; larga (2,5 s) = apagar (suelta PWR_HOLD)
 * - VOL+/VOL-: volumen (aun sin audio)
 * - el ESP32 queda en reset mientras no haya Bluetooth de verdad (era lo que mas gastaba) */
#define SCREEN_OFF_MS 30000
static bool screen_on = true, swallow_touch;
static uint32_t last_activity;

static void screen_set(bool on)
{
    if (on == screen_on) return;
    screen_on = on;
    if (on) {
        lcd_sleep(false);
        lv_obj_invalidate(lv_screen_active());
        lv_timer_handler();                            /* primer fotograma antes de dar luz */
        lcd_backlight(true);
    } else {
        lcd_backlight(false);
        lcd_sleep(true);
    }
    last_activity = board_ms;
}

static void activity(void)
{
    last_activity = board_ms;
    if (!screen_on) screen_set(true);
}

static void power_off(void)
{
    lcd_backlight(false);
    lcd_sleep(true);
    pin_set(GPIOC, 0, 0);                              /* ESP32 en reset */
    pin_set(GPIOC, 2, 0);                              /* PWR_HOLD: con bateria se apaga al soltar el boton */
    /* con el USB enchufado sigue con corriente: esperar a soltar y a otra pulsacion para volver a arrancar */
    while (pin_get(GPIOA, 0)) { watchdog_kick(); __asm volatile ("wfi"); }
    delay_ms(50);
    for (;;) {
        watchdog_kick();
        if (pin_get(GPIOA, 0)) REG(0xE000ED0C) = 0x05FA0004;   /* reiniciar = encender */
        __asm volatile ("wfi");
    }
}

static void buttons_tick(void)
{
    static uint32_t t_down, t_vol;
    static bool armed, down, long_done;                /* armed: no hacer caso hasta soltar el del arranque */
    bool b = pin_get(GPIOA, 0);
    if (!b) { if (down && !long_done && armed && board_ms - t_down > 30) { if (screen_on) screen_set(false); else activity(); }
              armed = true; down = false; long_done = false; }
    else if (!down) { down = true; t_down = board_ms; }
    else if (armed && !long_done && board_ms - t_down > 2500) {
        long_done = true;
        lcd_backlight(true);
        lv_obj_t *m = lv_obj_create(lv_layer_top());
        lv_obj_set_size(m, W, H);
        lv_obj_set_style_bg_color(m, lv_color_hex(0x000000), 0);
        lv_obj_t *l = lv_label_create(m);
        lv_label_set_text(l, "Apagando...");
        lv_obj_set_style_text_color(l, lv_color_hex(0xFFFFFF), 0);
        lv_obj_center(l);
        if (!screen_on) { lcd_sleep(false); screen_on = true; }
        for (int i = 0; i < 10; i++) { lv_timer_handler(); delay_ms(30); }
        delay_ms(600);
        power_off();
    }
    bool up = !pin_get(GPIOC, 3), dn = !pin_get(GPIOC, 6);
    if ((up || dn) && board_ms - t_vol > 200) {        /* repite cada 200 ms mientras se mantiene */
        t_vol = board_ms;
        bool was_off = !screen_on;
        activity();
        if (!was_off) player_set_volume(player_get()->volume + (up ? 5 : -5));
    }
}

static void read_touch(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    int16_t x, y;
    bool down = touch_read(&x, &y);
    if (down) last_activity = board_ms;
    if (swallow_touch) { if (!down) swallow_touch = false; down = false; }   /* el toque que encendio la pantalla */
    data->point.x = x;
    data->point.y = y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* ---------------------------------------------------------------- modo disco USB */
extern const lv_font_t noto_14, noto_b16, noto_b22;
static lv_obj_t *disk_act;
static bool disk_mode;

static lv_obj_t *text(lv_obj_t *p, const lv_font_t *f, uint32_t color, const char *t, int y)
{
    lv_obj_t *l = lv_label_create(p);
    lv_label_set_text(l, t);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(l, W - 24);
    lv_obj_align(l, LV_ALIGN_TOP_MID, 0, y);
    return l;
}

static void use_player_cb(lv_event_t *e) { (void)e; msc_eject(); }

static void show_disk_screen(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x15171C), 0);
    lv_obj_set_style_bg_grad_dir(scr, LV_GRAD_DIR_NONE, 0);
    text(scr, &noto_b22, 0xFFFFFF, "Conectado al ordenador", 40);
    text(scr, &noto_14, 0xD8DCE3, "La microSD aparece en el PC como un disco nuevo. "
         "Copia la m\u00fasica alli: cada carpeta es una lista.", 90);
    text(scr, &noto_14, 0x9AA3AF, "Cuando termines, expulsa el disco en el PC o desenchufa el cable.", 170);
    disk_act = text(scr, &noto_b16, 0x1ED760, "", 215);
    lv_obj_t *b = lv_button_create(scr);
    lv_obj_set_size(b, 190, 40);
    lv_obj_align(b, LV_ALIGN_BOTTOM_MID, 0, -16);
    lv_obj_set_style_bg_color(b, lv_color_hex(0x2A2F38), 0);
    lv_obj_add_event_cb(b, use_player_cb, LV_EVENT_CLICKED, 0);
    lv_obj_t *bl = lv_label_create(b);
    lv_label_set_text(bl, "Usar el reproductor");
    lv_obj_center(bl);
}

static void scan_and_show_player(void)
{
    lv_obj_t *scr = lv_screen_active();
    lv_obj_clean(scr);
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x15171C), 0);
    lv_obj_t *msg = lv_label_create(scr);
    lv_label_set_text(msg, "Leyendo la microSD...");
    lv_obj_set_style_text_color(msg, lv_color_hex(0xD8DCE3), 0);
    lv_obj_center(msg);
    for (int i = 0; i < 20; i++) { lv_timer_handler(); delay_ms(5); }
    watchdog_kick();
    lib_scan();
    model_library_changed();
    const lib_status_t *st = lib_status();
    msc_set_medium(st->sd == SD_OK, sd_blocks());
    lv_obj_clean(scr);
    ui_init();
    lv_timer_handler();
}

int main(void)
{
    board_init();
    watchdog_start();
    esp32_uart_init();
    pin_set(GPIOC, 0, 0);                              /* ESP32 en reset hasta que haya Bluetooth (el puente USB lo
                                                          suelta si un programa abre el puerto con DTR/RTS) */
    pin_pull(GPIOC, 3, PULL_UP); pin_pull(GPIOC, 6, PULL_UP);   /* VOL+, VOL- */
    if (board_hse_ok) { usb_init(); usb_bridge_start(); }

    lcd_init();
    touch_init();

    lv_init();
    lv_tick_set_cb(tick);
    lv_display_t *d = disp = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, buf1, buf2, sizeof buf1, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, read_touch);

    power_init();

    /* aviso mientras se lee la microSD (unos segundos con muchas canciones) */
    lv_obj_t *scr = lv_screen_active();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x15171C), 0);
    lv_obj_t *msg = lv_label_create(scr);
    lv_label_set_text(msg, "Leyendo la microSD...");
    lv_obj_set_style_text_color(msg, lv_color_hex(0xD8DCE3), 0);
    lv_obj_center(msg);
    for (int i = 0; i < 20; i++) { lv_timer_handler(); delay_ms(5); }
    lcd_backlight(true);

    lib_scan();
    msc_set_medium(lib_status()->sd == SD_OK, sd_blocks());
    model_tick_1s();                                   /* primera lectura de bateria */

    lv_obj_clean(scr);
    ui_init();
    lv_timer_handler();

    uint32_t t_sec = board_ms, t_ui = board_ms, t_diag = board_ms;
    bool diag_done = false;
    uint32_t t_lv = board_ms, t_poll = board_ms;
    last_activity = board_ms;
    for (;;) {
        watchdog_kick();
        msc_poll();
        buttons_tick();
        if (screen_on && board_ms - last_activity > SCREEN_OFF_MS) screen_set(false);
        if (!screen_on && board_ms - t_poll >= 60) {   /* con la pantalla apagada, mirar el tactil a mano */
            t_poll = board_ms;
            int16_t x, y;
            if (touch_read(&x, &y)) { swallow_touch = true; activity(); }
        }
        if (!disk_mode && msc_in_use()) { disk_mode = true; show_disk_screen(); }
        if (disk_mode && (msc_ejected() || usb_suspended || !power_usb())) {
            disk_mode = false;
            if (!msc_ejected()) msc_eject();           /* no volver a entrar hasta reconectar */
            scan_and_show_player();
        }
        if (disk_mode) {                               /* atender el USB primero; la pantalla, de vez en cuando */
            if (msc_last_io_ms() > last_activity && board_ms - msc_last_io_ms() < 100) last_activity = board_ms;
            if (screen_on && board_ms - t_lv >= 40) {
                t_lv = board_ms;
                lv_label_set_text(disk_act, board_ms - msc_last_io_ms() < 300 ? "Copiando..." : "");
                lv_timer_handler();
            }
            continue;
        }
        if (!screen_on) {                              /* sin dibujar: solo el segundero, y dormir */
            if (board_ms - t_sec >= 1000) { t_sec += 1000; model_tick_1s(); }
            if (!diag_done && board_ms - t_diag >= 8000) { diag_done = true; diag_save(); }
            __asm volatile ("wfi");
            continue;
        }
        uint32_t wait = lv_timer_handler();
        if (board_ms - t_sec >= 1000) { t_sec += 1000; model_tick_1s(); }
        if (board_ms - t_ui >= 250) { t_ui = board_ms; ui_refresh(); }
        /* el borrado de flash para el resumen para la CPU ~1 s: hacerlo cuando el USB ya esta enumerado */
        if (!diag_done && board_ms - t_diag >= 8000) { diag_done = true; diag_save(); }
        (void)wait;
        __asm volatile ("wfi");                        /* hasta la siguiente interrupcion (SysTick: 1 ms) */
    }
}
