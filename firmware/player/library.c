/* Euterpe - biblioteca real leida de la microSD (lib_* de model.h).
 * Cada carpeta con MP3 es un album (la raiz tambien). Titulo/artista/album de la etiqueta ID3v2 (o ID3v1) y, si no
 * hay, del nombre del archivo y de la carpeta. Duracion de la cabecera Xing/VBRI o del bitrate de la primera trama.
 * Canciones ordenadas por nombre de archivo con orden "natural" (2 antes que 10); carpetas por nombre. */
#include "library.h"
#include "sd.h"
#include "fat.h"
#include "board.h"
#include <string.h>

#define MAX_SONGS  1000
#define MAX_ALBUMS 150
#define MAX_DIRS   256
#define POOL_SIZE  (40 * 1024)

static album_t albums[MAX_ALBUMS];
static song_t songs[MAX_SONGS];
static lib_file_t files[MAX_SONGS];
static bool favs[MAX_SONGS];
static int n_albums, n_songs;
static char pool[POOL_SIZE];
static int pool_used;
static lib_status_t st;

int lib_album_count(void) { return n_albums; }
const album_t *lib_album(int i) { return &albums[i]; }
int lib_song_count(void) { return n_songs; }
const song_t *lib_song(int i) { return &songs[i]; }
int lib_recent_album(int k) { return k < 6 && k < n_albums ? k : -1; }   /* sin historial todavia: los primeros */
bool lib_is_fav(int s) { return s >= 0 && s < n_songs && favs[s]; }
void lib_set_fav(int s, bool f) { if (s >= 0 && s < n_songs) favs[s] = f; }
const lib_file_t *lib_file(int s) { return &files[s]; }
const lib_status_t *lib_status(void) { return &st; }

static const char *pool_add(const char *s, int n)
{
    if (n < 0) n = strlen(s);
    if (pool_used + n + 1 > POOL_SIZE) { st.pool_full = 1; return ""; }
    char *p = pool + pool_used;
    memcpy(p, s, n); p[n] = 0;
    pool_used += n + 1;
    return p;
}

/* ---------------------------------------------------------------- texto */
static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
static bool ends_with_mp3(const char *s)
{
    int n = strlen(s);
    return n > 4 && s[n - 4] == '.' && lower(s[n - 3]) == 'm' && lower(s[n - 2]) == 'p' && s[n - 1] == '3';
}
/* orden natural, sin distinguir mayusculas */
static int natcmp(const char *a, const char *b)
{
    while (*a && *b) {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9') {
            uint32_t x = 0, y = 0;
            while (*a >= '0' && *a <= '9') x = x * 10 + (*a++ - '0');
            while (*b >= '0' && *b <= '9') y = y * 10 + (*b++ - '0');
            if (x != y) return x < y ? -1 : 1;
            continue;
        }
        int ca = lower((uint8_t)*a), cb = lower((uint8_t)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (uint8_t)*a - (uint8_t)*b;
}
static int utf8_put(char *o, int n, int max, uint32_t c)
{
    if (c < 0x80) { if (n + 1 < max) o[n++] = c; }
    else if (c < 0x800) { if (n + 2 < max) { o[n++] = 0xC0 | (c >> 6); o[n++] = 0x80 | (c & 0x3F); } }
    else if (n + 3 < max) { o[n++] = 0xE0 | (c >> 12); o[n++] = 0x80 | ((c >> 6) & 0x3F); o[n++] = 0x80 | (c & 0x3F); }
    return n;
}
static void trim(char *s)
{
    int n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = 0;
}
/* texto ID3: enc 0 Latin-1, 1 UTF-16 con BOM, 2 UTF-16BE, 3 UTF-8 */
static void id3_text(const uint8_t *p, int len, char *o, int max)
{
    int n = 0;
    if (len < 1) { o[0] = 0; return; }
    int enc = p[0]; p++; len--;
    if (enc == 0) for (int i = 0; i < len && p[i]; i++) n = utf8_put(o, n, max, p[i]);
    else if (enc == 3) for (int i = 0; i < len && p[i] && n + 1 < max; i++) o[n++] = p[i];
    else {
        bool be = enc == 2;
        if (enc == 1 && len >= 2) { be = p[0] == 0xFE && p[1] == 0xFF; if ((p[0] == 0xFF && p[1] == 0xFE) || be) { p += 2; len -= 2; } }
        for (int i = 0; i + 1 < len; i += 2) {
            uint32_t c = be ? (p[i] << 8) | p[i + 1] : p[i] | (p[i + 1] << 8);
            if (!c) break;
            if (c >= 0xD800 && c < 0xE000) c = '?';   /* fuera del plano basico: no hay glifo */
            n = utf8_put(o, n, max, c);
        }
    }
    o[n] = 0;
    trim(o);
}

/* ---------------------------------------------------------------- MP3 */
static uint8_t buf[2048];

typedef struct { char title[96], artist[64], album[96]; uint16_t dur_s; } meta_t;

static uint32_t syncsafe(const uint8_t *p) { return (p[0] << 21) | (p[1] << 14) | (p[2] << 7) | p[3]; }
static uint32_t be32(const uint8_t *p) { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

static uint32_t read_id3v2(fat_file_t *f, meta_t *m)
{
    uint8_t h[10];
    if (fat_read(f, h, 10) != 10 || memcmp(h, "ID3", 3)) return 0;
    int ver = h[3];
    uint32_t tag = 10 + syncsafe(h + 6) + ((h[5] & 0x10) ? 10 : 0);
    int n = fat_read(f, buf, sizeof buf);              /* los marcos de texto van al principio (la portada despues) */
    if (n <= 0 || (h[5] & 0x80)) return tag;           /* "unsynchronisation" global: no leemos los textos */
    int i = 0;
    if (h[5] & 0x40 && ver >= 3) i += (ver == 4 ? syncsafe(buf) : be32(buf) + 4);   /* cabecera extendida */
    while (i + (ver == 2 ? 6 : 10) <= n) {
        const uint8_t *fr = buf + i;
        if (!fr[0]) break;                             /* relleno */
        uint32_t len; int hl;
        char id[5] = { 0 };
        if (ver == 2) { memcpy(id, fr, 3); len = (fr[3] << 16) | (fr[4] << 8) | fr[5]; hl = 6; }
        else { memcpy(id, fr, 4); len = ver == 4 ? syncsafe(fr + 4) : be32(fr + 4); hl = 10; }
        if (i + hl + (int)len > n) break;
        const uint8_t *d = fr + hl;
        if (!strcmp(id, "TIT2") || !strcmp(id, "TT2")) id3_text(d, len, m->title, sizeof m->title);
        else if (!strcmp(id, "TPE1") || !strcmp(id, "TP1")) id3_text(d, len, m->artist, sizeof m->artist);
        else if (!strcmp(id, "TALB") || !strcmp(id, "TAL")) id3_text(d, len, m->album, sizeof m->album);
        i += hl + len;
    }
    return tag;
}

static void read_id3v1(fat_file_t *f, meta_t *m)
{
    if (f->size < 128 || !fat_seek(f, f->size - 128) || fat_read(f, buf, 128) != 128 || memcmp(buf, "TAG", 3)) return;
    char *dst[3] = { m->title, m->artist, m->album };
    int max[3] = { sizeof m->title, sizeof m->artist, sizeof m->album };
    for (int k = 0; k < 3; k++) {
        if (dst[k][0]) continue;
        int n = 0;
        for (int i = 0; i < 30 && buf[3 + 30 * k + i]; i++) n = utf8_put(dst[k], n, max[k], buf[3 + 30 * k + i]);
        dst[k][n] = 0; trim(dst[k]);
    }
}

static uint16_t mp3_duration(fat_file_t *f, uint32_t start)
{
    static const uint16_t br1[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
    static const uint16_t br2[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
    static const uint16_t sr1[3] = { 44100, 48000, 32000 };
    if (!fat_seek(f, start)) return 0;
    int n = fat_read(f, buf, sizeof buf);
    for (int i = 0; i + 4 <= n; i++) {
        if (buf[i] != 0xFF || (buf[i + 1] & 0xE0) != 0xE0) continue;
        int ver = (buf[i + 1] >> 3) & 3, layer = (buf[i + 1] >> 1) & 3;   /* ver: 3 MPEG1, 2 MPEG2, 0 MPEG2.5 */
        int bri = buf[i + 2] >> 4, sri = (buf[i + 2] >> 2) & 3, mono = (buf[i + 3] >> 6) == 3;
        if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) continue;   /* solo Layer III */
        uint32_t kbps = ver == 3 ? br1[bri] : br2[bri];
        uint32_t sr = sr1[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
        uint32_t spf = ver == 3 ? 1152 : 576;
        int side = ver == 3 ? (mono ? 17 : 32) : (mono ? 9 : 17);
        const uint8_t *x = buf + i + 4 + side;
        uint32_t frames = 0;
        if (i + 4 + side + 12 <= n && (!memcmp(x, "Xing", 4) || !memcmp(x, "Info", 4)) && (x[7] & 1)) frames = be32(x + 8);
        else if (i + 36 + 18 <= n && !memcmp(buf + i + 36, "VBRI", 4)) frames = be32(buf + i + 36 + 14);
        if (frames) return (uint16_t)((uint64_t)frames * spf / sr);
        uint32_t audio = f->size - start;
        return (uint16_t)(audio / (kbps * 125));       /* kbps*1000/8 bytes por segundo */
    }
    return 0;
}

static void read_meta(int s, meta_t *m)
{
    fat_file_t f;
    fat_entry_t e; e.cluster = files[s].cluster; e.size = files[s].size;
    m->title[0] = m->artist[0] = m->album[0] = 0; m->dur_s = 0;
    fat_open(&f, &e);
    uint32_t start = read_id3v2(&f, m);
    if (!m->title[0] || !m->artist[0]) read_id3v1(&f, m);
    m->dur_s = mp3_duration(&f, start);
    files[s].audio_start = start;
}

/* ---------------------------------------------------------------- recorrido de carpetas */
typedef struct { uint32_t cluster; const char *name; } dir_t;
static dir_t dirs[MAX_DIRS];
static int n_dirs;

static const uint32_t palette[] = { 0x2E8B57, 0x3B4CC0, 0xD94F8C, 0xB8452C, 0x1E88A8, 0x6A6F78, 0x8E5BD0, 0xE0A21B };

static bool skip_name(const char *n)
{
    return n[0] == '.' || !strcmp(n, "System Volume Information") || !strncmp(n, "$RECYCLE", 8) || !strcmp(n, "LOST.DIR");
}

/* Un album = una carpeta de la raiz. Sus MP3 y los de sus subcarpetas (CD1, CD2...) van todos a ese album;
 * los MP3 sueltos en la raiz no se usan. */
static void scan_album(const dir_t *d)
{
    fat_dir_t it;
    static fat_entry_t e;
    uint32_t q[32];                                    /* carpetas pendientes de este album */
    int nq = 0, first = n_songs;
    q[nq++] = d->cluster;
    for (int qi = 0; qi < nq; qi++) {
        fat_opendir(&it, q[qi]);
        n_dirs++;
        while (fat_readdir(&it, &e)) {
            if (skip_name(e.name)) continue;
            if (e.is_dir) { if (nq < 32 && e.cluster) q[nq++] = e.cluster; }
            else if (ends_with_mp3(e.name) && e.size > 0 && e.cluster) {
                if (n_songs >= MAX_SONGS) { st.too_many = 1; continue; }
                watchdog_kick();                       /* con muchas canciones la lectura tarda */
                songs[n_songs].title = pool_add(e.name, strlen(e.name) - 4);   /* de momento, el nombre sin ".mp3" */
                files[n_songs].cluster = e.cluster; files[n_songs].size = e.size;
                n_songs++;
            }
        }
    }
    if (n_songs == first) return;
    if (n_albums >= MAX_ALBUMS) { n_songs = first; st.too_many = 1; return; }
    /* canciones de esta carpeta en orden natural de nombre de archivo */
    for (int a = first + 1; a < n_songs; a++)
        for (int b = a; b > first && natcmp(songs[b].title, songs[b - 1].title) < 0; b--) {
            song_t t = songs[b]; songs[b] = songs[b - 1]; songs[b - 1] = t;
            lib_file_t u = files[b]; files[b] = files[b - 1]; files[b - 1] = u;
        }
    album_t *al = &albums[n_albums];
    static meta_t m;
    const char *alb_title = 0, *alb_artist = 0;
    for (int s = first; s < n_songs; s++) {
        watchdog_kick();
        read_meta(s, &m);
        if (m.title[0]) songs[s].title = pool_add(m.title, -1);
        songs[s].dur_s = m.dur_s;
        songs[s].album = n_albums;
        if (!alb_title && m.album[0]) alb_title = pool_add(m.album, -1);
        if (!alb_artist && m.artist[0]) alb_artist = pool_add(m.artist, -1);
    }
    al->title = d->name;                               /* la lista se llama como su carpeta */
    (void)alb_title;
    al->artist = alb_artist ? alb_artist : "";
    al->first_song = first;
    al->n_songs = n_songs - first;
    uint32_t h = 0;
    for (const char *p = al->title; *p; p++) h = h * 31 + (uint8_t)*p;
    al->color = palette[h % 8];
    al->cover = NULL;
    n_albums++;
}

void lib_scan(void)
{
    memset(&st, 0, sizeof st);
    n_albums = n_songs = n_dirs = 0; pool_used = 0;
    uint32_t t0 = board_ms;
    st.sd = sd_init();
    if (st.sd != SD_OK) return;
    st.size_mb = sd_size_mb();
    st.fat = fat_mount();
    if (st.fat != FAT_OK) return;
    /* carpetas de la raiz en orden natural */
    fat_dir_t it;
    static fat_entry_t e;
    int n_root = 0;
    fat_root(&it);
    while (fat_readdir(&it, &e))
        if (e.is_dir && e.cluster && !skip_name(e.name) && n_root < MAX_DIRS)
            dirs[n_root++] = (dir_t){ e.cluster, pool_add(e.name, -1) };
    for (int a = 1; a < n_root; a++)
        for (int b = a; b > 0 && natcmp(dirs[b].name, dirs[b - 1].name) < 0; b--) { dir_t t = dirs[b]; dirs[b] = dirs[b - 1]; dirs[b - 1] = t; }
    for (int k = 0; k < n_root; k++) scan_album(&dirs[k]);
    st.dirs = n_dirs;
    st.scan_ms = board_ms - t0;
    st.read_retries = sd_errors();
    st.pool_used = pool_used;
}
