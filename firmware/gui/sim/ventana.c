/* Emulador de Euterpe en el PC, con ventana: la misma interfaz (ui/ui.c) que en la placa, con la biblioteca,
 * el reproductor y el Bluetooth de mentira (fake/fake_model.c). El ratón hace de dedo.
 * Ventana X11 (en WSL sale en el escritorio de Windows gracias a WSLg).
 * Uso: ./euterpe_ventana [zoom]   (zoom 1..4, por defecto 2)   Teclas: Esc o q = salir */
#include "lvgl.h"
#include "../ui/ui.h"
#include "../ui/model.h"
#include "../fake/fake_model.h"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

#define W 240
#define H 320

static int zoom = 2;
static uint16_t drawbuf[W * H];
static uint32_t *pix;            /* imagen de la ventana (W*zoom x H*zoom, 32 bits) */
static Display *dpy;
static Window win;
static GC gc;
static XImage *img;
static int mouse_x, mouse_y, mouse_down;

static uint32_t ms_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000u + t.tv_nsec / 1000000u);
}

static void flush(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    const uint16_t *p = (const uint16_t *)px;
    int ww = W * zoom;
    for (int y = a->y1; y <= a->y2; y++)
        for (int x = a->x1; x <= a->x2; x++) {
            uint16_t c = *p++;
            uint32_t rgb = (uint32_t)((c >> 11) << 3 | (c >> 13)) << 16 |
                           (uint32_t)(((c >> 5) & 63) << 2 | ((c >> 9) & 3)) << 8 |
                           (uint32_t)((c & 31) << 3 | ((c >> 2) & 7));
            for (int dy = 0; dy < zoom; dy++)
                for (int dx = 0; dx < zoom; dx++) pix[(y * zoom + dy) * ww + x * zoom + dx] = rgb;
        }
    if (lv_display_flush_is_last(d)) {
        XPutImage(dpy, win, gc, img, 0, 0, 0, 0, W * zoom, H * zoom);
        XFlush(dpy);
    }
    lv_display_flush_ready(d);
}

static void read_mouse(lv_indev_t *in, lv_indev_data_t *data)
{
    (void)in;
    data->point.x = mouse_x;
    data->point.y = mouse_y;
    data->state = mouse_down ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

/* Devuelve 0 cuando hay que salir */
static int x11_events(void)
{
    while (XPending(dpy)) {
        XEvent e;
        XNextEvent(dpy, &e);
        switch (e.type) {
        case Expose:
            XPutImage(dpy, win, gc, img, 0, 0, 0, 0, W * zoom, H * zoom);
            break;
        case ButtonPress:
        case ButtonRelease:
            if (e.xbutton.button == Button1) mouse_down = (e.type == ButtonPress);
            /* fallthrough */
        case MotionNotify: {
            int x = (e.type == MotionNotify ? e.xmotion.x : e.xbutton.x) / zoom;
            int y = (e.type == MotionNotify ? e.xmotion.y : e.xbutton.y) / zoom;
            mouse_x = x < 0 ? 0 : x >= W ? W - 1 : x;
            mouse_y = y < 0 ? 0 : y >= H ? H - 1 : y;
            break;
        }
        case KeyPress: {
            KeySym k = XLookupKeysym(&e.xkey, 0);
            if (k == XK_Escape || k == XK_q) return 0;
            break;
        }
        case ClientMessage:
            return 0;   /* botón de cerrar la ventana */
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        zoom = atoi(argv[1]);
        if (zoom < 1 || zoom > 4) { fprintf(stderr, "zoom tiene que ser 1, 2, 3 o 4\n"); return 1; }
    }
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        fprintf(stderr, "No puedo abrir la pantalla X11 (DISPLAY=%s). En WSL hace falta WSLg.\n",
                getenv("DISPLAY") ? getenv("DISPLAY") : "(vacío)");
        return 1;
    }
    int scr = DefaultScreen(dpy);
    win = XCreateSimpleWindow(dpy, RootWindow(dpy, scr), 0, 0, W * zoom, H * zoom, 0, 0, 0);
    XStoreName(dpy, win, "Euterpe");
    XSizeHints *sh = XAllocSizeHints();      /* tamaño fijo: es la pantalla del reproductor */
    sh->flags = PMinSize | PMaxSize;
    sh->min_width = sh->max_width = W * zoom;
    sh->min_height = sh->max_height = H * zoom;
    XSetWMNormalHints(dpy, win, sh);
    XFree(sh);
    Atom del = XInternAtom(dpy, "WM_DELETE_WINDOW", False);
    XSetWMProtocols(dpy, win, &del, 1);
    XSelectInput(dpy, win, ExposureMask | ButtonPressMask | ButtonReleaseMask | PointerMotionMask | KeyPressMask);
    XMapWindow(dpy, win);
    gc = DefaultGC(dpy, scr);
    pix = calloc((size_t)W * zoom * H * zoom, 4);
    img = XCreateImage(dpy, DefaultVisual(dpy, scr), 24, ZPixmap, 0, (char *)pix, W * zoom, H * zoom, 32, 0);

    lv_init();
    lv_tick_set_cb(ms_now);
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, drawbuf, NULL, sizeof drawbuf, LV_DISPLAY_RENDER_MODE_PARTIAL);
    lv_display_set_flush_cb(d, flush);
    lv_indev_t *in = lv_indev_create();
    lv_indev_set_type(in, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(in, read_mouse);

    ui_init();

    uint32_t t_sec = ms_now(), t_ui = t_sec;
    while (x11_events()) {
        uint32_t now = ms_now();
        if (now - t_sec >= 1000) { t_sec += 1000; fake_tick_1s(); }
        if (now - t_ui >= 250) { t_ui = now; ui_refresh(); }
        uint32_t espera = lv_timer_handler();
        usleep((espera > 10 ? 10 : espera) * 1000);
    }
    XCloseDisplay(dpy);
    return 0;
}
