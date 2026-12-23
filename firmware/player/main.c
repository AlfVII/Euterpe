/* Euterpe - reproductor. Interfaz (firmware/gui/ui) en la pantalla real con el tactil, biblioteca real de la
 * microSD (library.c) y bateria real (power.c). La reproduccion y el Bluetooth aun son simulados (model_board.c).
 * Sigue teniendo el USB de siempre: dfu-util para grabarlo sin botones y /dev/ttyACM0 como puente al ESP32. */
#include "board.h"
#include "lcd.h"
#include "touch.h"
#include "lvgl.h"
#include "ui/ui.h"
#include "model_board.h"
#include "library.h"
#include "power.h"
#include "diag.h"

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

static void read_touch(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    int16_t x, y;
    bool down = touch_read(&x, &y);
    data->point.x = x;
    data->point.y = y;
    data->state = down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

int main(void)
{
    board_init();
    esp32_uart_init();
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
    model_tick_1s();                                   /* primera lectura de bateria */

    lv_obj_clean(scr);
    ui_init();
    lv_timer_handler();

    uint32_t t_sec = board_ms, t_ui = board_ms, t_diag = board_ms;
    bool diag_done = false;
    for (;;) {
        uint32_t wait = lv_timer_handler();
        if (board_ms - t_sec >= 1000) { t_sec += 1000; model_tick_1s(); }
        if (board_ms - t_ui >= 250) { t_ui = board_ms; ui_refresh(); }
        /* el borrado de flash para el resumen para la CPU ~1 s: hacerlo cuando el USB ya esta enumerado */
        if (!diag_done && board_ms - t_diag >= 8000) { diag_done = true; diag_save(); }
        (void)wait;
    }
}
