/* Euterpe - la microSD como disco USB (Mass Storage, Bulk-Only Transport + SCSI), interfaz 3 del dispositivo
 * compuesto de usb_dfu_rt.c (se compila con -DUSB_MSC). EP3 OUT/IN bulk de 64 bytes.
 * La interrupcion USB solo mueve paquetes; los comandos SCSI y la SD se atienden en msc_poll() (bucle principal). */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* --- desde usb_dfu_rt.c, en la interrupcion */
void msc_usb_reset(void);                              /* reset del bus: endpoints desactivados */
void msc_usb_configured(void);                         /* SET_CONFIGURATION: activar EP3 */
void msc_bot_reset(void);                              /* peticion de clase Bulk-Only Mass Storage Reset */
void msc_clear_halt(uint8_t ep);                       /* CLEAR_FEATURE(ENDPOINT_HALT) */
void msc_set_halt(uint8_t ep);
bool msc_halted(uint8_t ep);
void msc_rx(uint32_t bcnt);                            /* paquete OUT del EP3 en el FIFO de recepcion */
void msc_out_irq(void);                                /* DOEPINT(3) */
void msc_in_irq(void);                                 /* DIEPINT(3) */

/* --- desde el bucle principal */
void msc_set_medium(bool present, uint32_t blocks);    /* tarjeta lista (o no) y su capacidad */
void msc_poll(void);                                   /* llamar muy a menudo */
bool msc_in_use(void);                                 /* el ordenador esta usando el disco */
bool msc_ejected(void);                                /* el ordenador lo ha expulsado */
void msc_eject(void);                                  /* soltar el disco desde el reproductor */
uint32_t msc_last_io_ms(void);                         /* ultimo READ/WRITE (para el indicador de actividad) */
extern volatile bool usb_suspended;                    /* bus en suspension (PC dormido o cable sin datos) */
