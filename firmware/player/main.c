/* Euterpe - reproductor. De momento: interfaz (firmware/gui/ui) en la pantalla real con el tactil, y la
 * biblioteca/reproductor de mentira (gui/fake). Sigue teniendo el USB de siempre: dfu-util para grabarlo sin
 * botones y /dev/ttyACM0 como puente al ESP32. */
#include "board.h"
#include "lcd.h"
#include "touch.h"
#include "lvgl.h"
#include "ui/ui.h"
#include "fake/fake_model.h"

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

    ui_init();
    lv_timer_handler();
    lcd_backlight(true);

    uint32_t t_sec = board_ms, t_ui = board_ms;
    for (;;) {
        uint32_t wait = lv_timer_handler();
        if (board_ms - t_sec >= 1000) { t_sec += 1000; fake_tick_1s(); }
        if (board_ms - t_ui >= 250) { t_ui = board_ms; ui_refresh(); }
        (void)wait;
    }
}
