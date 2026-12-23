/* Euterpe - microSD por SDIO (PC8-11 D0-D3, PC12 CLK, PD2 CMD), bloques de 512 bytes. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* resultado de sd_init(): mismo significado que sd_stage del firmware de prueba */
enum { SD_NO_CLOCK = 0, SD_NO_CARD = 1, SD_NOT_READY = 2, SD_FAIL_CID = 3, SD_FAIL_RCA = 4, SD_FAIL_CSD = 5,
       SD_FAIL_SELECT = 6, SD_FAIL_READ1 = 7, SD_FAIL_4BIT = 8, SD_FAIL_READ4 = 9, SD_OK = 100 };

int sd_init(void);                                     /* devuelve SD_OK o la fase en que fallo */
bool sd_read(uint32_t lba, void *buf);                 /* un bloque de 512 bytes (con reintentos) */
uint32_t sd_size_mb(void);
uint32_t sd_blocks(void);                              /* capacidad en bloques de 512 */
/* escritura de varios bloques seguidos: begin(lba), block() por cada 512 bytes, end() */
bool sd_write_begin(uint32_t lba);
bool sd_write_block(const void *buf);
bool sd_write_end(void);
uint32_t sd_errors(void);                              /* lecturas que necesitaron reintento */
