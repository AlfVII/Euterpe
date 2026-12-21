#pragma once
#include <stdint.h>
#include <stdbool.h>
bool touch_init(void);
bool touch_read(int16_t *x, int16_t *y);
