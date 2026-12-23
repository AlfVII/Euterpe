#pragma once
#include <stdint.h>
#include <stdbool.h>
void lcd_init(void);
void lcd_backlight(bool on);
/* envia una zona por DMA (RGB565 nativo, como LVGL) y llama a done() desde la interrupcion al terminar */
void lcd_draw_async(int x1, int y1, int x2, int y2, const uint16_t *px, void (*done)(void));
void DMA2_Stream3_IRQHandler(void);
void lcd_sleep(bool sleep);              /* pantalla en reposo (con la retroiluminacion apagada aparte) */
