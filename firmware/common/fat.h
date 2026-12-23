/* Euterpe - FAT32 de solo lectura sobre sd.c, con nombres largos (LFN, en UTF-8). Sin malloc. */
#pragma once
#include <stdint.h>
#include <stdbool.h>

enum { FAT_OK = 0, FAT_READ_ERR = 1, FAT_NO_FS = 2, FAT_EXFAT = 3, FAT_FAT16 = 4 };

int fat_mount(void);                                   /* FAT_OK o el motivo */

typedef struct {
    char name[128];                                    /* nombre largo en UTF-8 (o el 8.3 si no tiene) */
    uint32_t cluster, size;
    bool is_dir;
} fat_entry_t;

typedef struct { uint32_t cluster, sector_in_cluster, index; } fat_dir_t;   /* index: entrada dentro del sector */

void fat_root(fat_dir_t *d);
void fat_opendir(fat_dir_t *d, uint32_t cluster);
bool fat_readdir(fat_dir_t *d, fat_entry_t *e);        /* false al terminar; salta ".", ".." y borrados */

typedef struct { uint32_t first, cluster, size, pos; } fat_file_t;
void fat_open(fat_file_t *f, const fat_entry_t *e);
bool fat_seek(fat_file_t *f, uint32_t pos);
int fat_read(fat_file_t *f, void *buf, int n);        /* bytes leidos, -1 si error */
