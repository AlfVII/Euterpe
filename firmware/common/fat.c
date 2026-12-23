/* Euterpe - FAT32 de solo lectura (ver fat.h). Una cache de 1 sector para datos y otra para la FAT. */
#include "fat.h"
#include "sd.h"
#include <string.h>

static uint32_t part_lba, fat_lba, data_lba, root_cluster, spc;   /* spc = sectores por cluster */
static uint8_t secbuf[512] __attribute__((aligned(4)));
static uint32_t sec_cached = 0xFFFFFFFF;
static uint32_t fatbuf[128];
static uint32_t fat_cached = 0xFFFFFFFF;

static uint16_t rd16(const uint8_t *p) { return p[0] | (p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24); }

static const uint8_t *sector(uint32_t lba)
{
    if (lba != sec_cached) {
        if (!sd_read(lba, secbuf)) { sec_cached = 0xFFFFFFFF; return 0; }
        sec_cached = lba;
    }
    return secbuf;
}

static uint32_t next_cluster(uint32_t c)
{
    uint32_t lba = fat_lba + c / 128;
    if (lba != fat_cached) {
        if (!sd_read(lba, fatbuf)) { fat_cached = 0xFFFFFFFF; return 0x0FFFFFFF; }
        fat_cached = lba;
    }
    return fatbuf[c % 128] & 0x0FFFFFFF;
}
static bool end_of_chain(uint32_t c) { return c < 2 || c >= 0x0FFFFFF8; }
static uint32_t cluster_lba(uint32_t c) { return data_lba + (c - 2) * spc; }

static int check_vbr(uint32_t lba)
{
    const uint8_t *b = sector(lba);
    if (!b) return FAT_READ_ERR;
    if (!memcmp(b + 3, "EXFAT   ", 8)) return FAT_EXFAT;
    if (b[510] != 0x55 || b[511] != 0xAA || rd16(b + 11) != 512) return FAT_NO_FS;
    if (rd16(b + 22) != 0) return FAT_FAT16;           /* FAT16: sectores de FAT en el campo de 16 bits */
    spc = b[13];
    uint32_t reserved = rd16(b + 14), nfats = b[16], fatsz = rd32(b + 36);
    if (!spc || !nfats || !fatsz) return FAT_NO_FS;
    part_lba = lba;
    fat_lba = lba + reserved;
    data_lba = fat_lba + nfats * fatsz;
    root_cluster = rd32(b + 44);
    return FAT_OK;
}

int fat_mount(void)
{
    const uint8_t *b = sector(0);
    if (!b) return FAT_READ_ERR;
    if (b[510] != 0x55 || b[511] != 0xAA) return FAT_NO_FS;
    /* MBR: primera particion no vacia. Si el sector 0 ya es el arranque FAT (sin particiones), usarlo. */
    if (b[0] == 0xEB || b[0] == 0xE9) {
        int r = check_vbr(0);
        if (r != FAT_NO_FS) return r;
        b = sector(0);
        if (!b) return FAT_READ_ERR;
    }
    for (int i = 0; i < 4; i++) {
        const uint8_t *p = b + 446 + 16 * i;
        uint32_t start = rd32(p + 8);
        if (p[4] && start) return check_vbr(start);
    }
    return FAT_NO_FS;
}

void fat_opendir(fat_dir_t *d, uint32_t cluster) { d->cluster = cluster; d->sector_in_cluster = 0; d->index = 0; }
void fat_root(fat_dir_t *d) { fat_opendir(d, root_cluster); }

/* UTF-16 (BMP) -> UTF-8 */
static int put_utf8(char *o, int n, int max, uint16_t c)
{
    if (c < 0x80) { if (n + 1 < max) o[n++] = (char)c; }
    else if (c < 0x800) { if (n + 2 < max) { o[n++] = 0xC0 | (c >> 6); o[n++] = 0x80 | (c & 0x3F); } }
    else if (n + 3 < max) { o[n++] = 0xE0 | (c >> 12); o[n++] = 0x80 | ((c >> 6) & 0x3F); o[n++] = 0x80 | (c & 0x3F); }
    return n;
}

bool fat_readdir(fat_dir_t *d, fat_entry_t *e)
{
    static uint16_t lfn[260];
    int lfn_len = 0; uint8_t lfn_sum = 0; bool lfn_ok = false;
    while (!end_of_chain(d->cluster)) {
        const uint8_t *b = sector(cluster_lba(d->cluster) + d->sector_in_cluster);
        if (!b) return false;
        const uint8_t *de = b + 32 * d->index;
        /* avanzar a la siguiente entrada */
        if (++d->index == 16) {
            d->index = 0;
            if (++d->sector_in_cluster == spc) { d->sector_in_cluster = 0; d->cluster = next_cluster(d->cluster); }
        }
        if (de[0] == 0x00) { d->cluster = 0x0FFFFFFF; return false; }   /* fin del directorio */
        if (de[0] == 0xE5) { lfn_ok = false; continue; }
        uint8_t attr = de[11];
        if (attr == 0x0F) {                            /* trozo de nombre largo (vienen del ultimo al primero) */
            int seq = de[0] & 0x1F;
            if (de[0] & 0x40) { lfn_len = seq * 13; lfn_sum = de[13]; lfn_ok = seq >= 1 && seq <= 20; memset(lfn, 0xFF, sizeof lfn); }
            if (!lfn_ok || seq < 1 || seq > 20 || de[13] != lfn_sum) { lfn_ok = false; continue; }
            static const uint8_t off[13] = { 1, 3, 5, 7, 9, 14, 16, 18, 20, 22, 24, 28, 30 };
            for (int k = 0; k < 13; k++) lfn[(seq - 1) * 13 + k] = rd16(de + off[k]);
            continue;
        }
        if (attr & 0x08) { lfn_ok = false; continue; }   /* etiqueta de volumen */
        if (de[0] == '.') { lfn_ok = false; continue; }
        uint8_t sum = 0;
        for (int k = 0; k < 11; k++) sum = ((sum & 1) << 7) + (sum >> 1) + de[k];
        int n = 0;
        if (lfn_ok && sum == lfn_sum) {
            for (int k = 0; k < lfn_len && lfn[k] && lfn[k] != 0xFFFF; k++) n = put_utf8(e->name, n, sizeof e->name, lfn[k]);
        } else {                                       /* nombre 8.3 (con minusculas si el bit NT lo indica) */
            for (int k = 0; k < 8 && de[k] != ' '; k++) e->name[n++] = (de[12] & 0x08 && de[k] >= 'A' && de[k] <= 'Z') ? de[k] + 32 : de[k];
            if (de[8] != ' ') {
                e->name[n++] = '.';
                for (int k = 8; k < 11 && de[k] != ' '; k++) e->name[n++] = (de[12] & 0x10 && de[k] >= 'A' && de[k] <= 'Z') ? de[k] + 32 : de[k];
            }
        }
        e->name[n] = 0;
        lfn_ok = false;
        e->is_dir = attr & 0x10;
        e->cluster = (rd16(de + 20) << 16) | rd16(de + 26);
        e->size = rd32(de + 28);
        return true;
    }
    return false;
}

void fat_open(fat_file_t *f, const fat_entry_t *e) { f->first = f->cluster = e->cluster; f->size = e->size; f->pos = 0; }

bool fat_seek(fat_file_t *f, uint32_t pos)
{
    /* convenio: f->cluster es siempre el cluster que contiene f->pos (fat_read avanza al cruzar el limite) */
    if (pos >= f->size) { f->pos = f->size; return true; }
    uint32_t csize = spc * 512, c = f->first;
    for (uint32_t k = 0; k < pos / csize; k++) {
        c = next_cluster(c);
        if (end_of_chain(c)) return false;
    }
    f->cluster = c; f->pos = pos;
    return true;
}

int fat_read(fat_file_t *f, void *buf, int n)
{
    uint8_t *o = buf;
    int got = 0;
    uint32_t csize = spc * 512;
    while (got < n && f->pos < f->size) {
        uint32_t in_cluster = f->pos % csize;
        const uint8_t *b = sector(cluster_lba(f->cluster) + in_cluster / 512);
        if (!b) return -1;
        uint32_t off = f->pos % 512, k = 512 - off;
        if (k > (uint32_t)(n - got)) k = n - got;
        if (k > f->size - f->pos) k = f->size - f->pos;
        memcpy(o + got, b + off, k);
        got += k; f->pos += k;
        if (f->pos % csize == 0 && f->pos < f->size) {
            f->cluster = next_cluster(f->cluster);
            if (end_of_chain(f->cluster)) return -1;
        }
    }
    return got;
}
