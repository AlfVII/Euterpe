/* Euterpe - biblioteca de la microSD (implementa lib_* de gui/ui/model.h) */
#pragma once
#include "ui/model.h"

typedef struct { uint32_t cluster, size, audio_start; } lib_file_t;   /* para el futuro decodificador MP3 */

typedef struct {
    int sd;                     /* SD_OK (100) o fase de sd_init() que fallo */
    int fat;                    /* FAT_OK (0) o motivo (fat.h) */
    uint32_t size_mb, scan_ms, read_retries, dirs, pool_used;
    uint8_t too_many, pool_full;
} lib_status_t;

void lib_scan(void);                                   /* monta la SD y lee la biblioteca (unos segundos) */
const lib_status_t *lib_status(void);
const lib_file_t *lib_file(int song);
