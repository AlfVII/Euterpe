#pragma once
/* Bluetooth de la placa: las funciones bt_* de ui/model.h, hablando con el ESP32 por su UART (ver bt.c). */
void bt_init(void);                     /* despues de usb_bridge_start() */
void bt_poll(void);                     /* en cada vuelta del bucle principal */
void bt_set_volume(int v);              /* 0-100: se lo manda al ESP32 (y otra vez cada vez que se conecta) */
