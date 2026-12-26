/* Euterpe - Bluetooth de la placa: las funciones bt_* de ui/model.h.
 *
 * El Bluetooth lo lleva el ESP32 (firmware/esp32_bt_tono). El STM32 habla con el por el mismo UART que el puente USB
 * (USART2 <-> UART0 del ESP32, 921600): ve pasar todo lo que el ESP32 escribe y mete sus ordenes en la cola del puente.
 * Por ese UART van tambien los mensajes para personas del ESP32 y el trafico de esptool, asi que el protocolo son
 * lineas que empiezan por '$' y acaban en "*XX" (XOR en hexadecimal de lo que hay entre el '$' y el '*', como NMEA);
 * todo lo demas se ignora. Los campos van separados por comas y el nombre, que puede llevar comas, es el ultimo.
 *
 *   ESP32 -> STM32
 *     $S,<estado>,<mac>,<nombre>       estado: 0 parado, 1 buscando, 2 conectando, 3 conectado. mac y nombre: los
 *                                      cascos a los que se conecta o esta conectado (vacios si no hay). Lo manda al
 *                                      cambiar y cada 2 s: si deja de llegar, el Bluetooth no esta disponible.
 *     $D,<mac>,<conocido>,<rssi>,<nombre>   unos cascos: vistos en la busqueda (con rssi en dBm) o los ultimos
 *                                      emparejados (conocido = 1; rssi vacio si ahora no se ven).
 *   STM32 -> ESP32
 *     $F          buscar cascos            $K,<mac>    conectar            $X    desconectar / dejar de buscar
 *     $V,<0-100>  volumen (el ESP32 lo aplica al audio que manda; al arrancar tiene el suyo: se le repite al conectar)
 *
 * Musica (model_board.c): el STM32 lee el MP3 de la microSD y se lo manda tal cual al ESP32, que lo decodifica.
 *   STM32 -> ESP32
 *     $N,<n>,<seg>,<suena>   cancion nueva (o salto): tira lo que tuviera. n: numero de envio (1-99) para no mezclar
 *                            respuestas viejas; seg: segundo de la cancion por el que empieza; suena: 1, o 0 en pausa
 *     $M,<len>               detras de la linea van len bytes del MP3, sin mas (len <= 512)
 *     $E                     no hay mas bytes de esta cancion          $A,<0|1>   pausa / sigue
 *     $Q                     parar y tirar lo que quede
 *   ESP32 -> STM32
 *     $P,<n>,<limite>,<seg>,<fin>   cada 100 ms mientras hay cancion: limite = bytes del envio n que admite en total
 *                            (los ya recibidos mas el hueco libre); seg: segundo que suena; fin: 1 si ya sono todo
 *
 * mac: 12 digitos hexadecimales.
 *
 * Energia: el ESP32 es lo que mas gasta, asi que solo esta encendido mientras se usa. Arranca encendido (para que se
 * vuelva a conectar a los ultimos cascos) y, si pasa IDLE_OFF_MS sin cascos conectados ni busqueda, se le deja en reset
 * (EN = PC0 a 0). "Buscar" o tocar unos cascos de la lista lo despierta y le manda la orden en cuanto contesta. */
#include "bt.h"
#include "board.h"
#include "ui/model.h"
#include <string.h>

#define ESP_BAUD 921600u
#define ALIVE_MS 6000u                  /* sin $S en este tiempo: el ESP32 no responde */
#define HOST_QUIET_MS 2000u             /* el PC ha usado el puente hace menos que esto: no meterse por medio */
#define IDLE_OFF_MS 60000u              /* sin cascos ni busqueda este tiempo: ESP32 a dormir (en reset) */
#define MAX_DEVS 8

/* ---------------------------------------------------------------- lo que llega del ESP32 (desde la interrupcion) */
#define RXN 1024
static uint8_t rx[RXN];
static volatile uint32_t rx_h, rx_t;
static void rx_tap(uint8_t c)
{
    uint32_t n = (rx_h + 1) & (RXN - 1);
    if (n != rx_t) { rx[rx_h] = c; rx_h = n; }         /* si no cabe se pierde: la linea no pasara el XOR */
}

/* ---------------------------------------------------------------- estado */
typedef struct { bt_dev_t d; uint8_t mac[6]; } dev_t;
static dev_t devs[MAX_DEVS];
static int n_devs;
static bt_state_t state = BT_UNAVAILABLE;
static char target[32];                 /* los cascos a los que se conecta / esta conectado */
static uint32_t revision, last_s_ms, last_host_ms, host_bytes_seen, idle_since;
static bool esp_on = true;              /* EN alto (board.c lo deja asi al arrancar) */
static bool alive;                      /* ha llegado un $S desde que esta encendido y no ha caducado */
static enum { PEND_NONE, PEND_SCAN, PEND_CONNECT } pending;   /* orden a mandar en cuanto el ESP32 conteste */
static uint8_t pending_mac[6];
static uint8_t volume;                  /* 0-100, el que quiere el reproductor */
static bool volume_dirty;               /* el ESP32 aun no lo tiene */
static uint32_t volume_ms;

bt_state_t bt_state(void) { return state; }
const char *bt_connected_name(void) { return (state == BT_CONNECTED || state == BT_CONNECTING) && target[0] ? target : NULL; }
int bt_dev_count(void) { return n_devs; }
const bt_dev_t *bt_dev(int i) { return &devs[i].d; }
uint32_t bt_revision(void) { return revision; }

/* ---------------------------------------------------------------- lineas */
static int hex(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
static bool parse_mac(const char *s, uint8_t mac[6])   /* 12 digitos seguidos de ',' */
{
    for (int i = 0; i < 6; i++) {
        int a = hex(s[2 * i]), b = a < 0 ? -1 : hex(s[2 * i + 1]);
        if (b < 0) return false;
        mac[i] = (uint8_t)(a << 4 | b);
    }
    return s[12] == ',';
}
/* copia un nombre UTF-8 sin partir un caracter por la mitad */
static void copy_name(char *dst, size_t size, const char *src)
{
    size_t n = strlen(src);
    if (n >= size) {
        n = size - 1;
        while (n && ((uint8_t)src[n] & 0xC0) == 0x80) n--;
    }
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void on_state(const char *f)                    /* "<estado>,<mac>,<nombre>" */
{
    bt_state_t st;
    if (f[1] != ',') return;
    switch (f[0]) {
    case '0': st = BT_IDLE; break;
    case '1': st = BT_SCANNING; break;
    case '2': st = BT_CONNECTING; break;
    case '3': st = BT_CONNECTED; break;
    default: return;
    }
    const char *name = strchr(f + 2, ',');
    if (!name) return;
    char t[sizeof target];
    copy_name(t, sizeof t, name + 1);
    last_s_ms = board_ms;
    if (!alive || (st == BT_CONNECTED && state != BT_CONNECTED)) volume_dirty = true;   /* ESP32 recien arrancado o conectado */
    alive = true;
    esp_on = true;                                     /* si estaba dormido, lo ha despertado el PC por el puente */
    if (st != state || strcmp(t, target)) { state = st; strcpy(target, t); revision++; }
}

static void on_device(const char *f)                   /* "<mac>,<conocido>,<rssi>,<nombre>" */
{
    uint8_t mac[6];
    if (!parse_mac(f, mac)) return;
    f += 13;
    if ((f[0] != '0' && f[0] != '1') || f[1] != ',') return;
    bool known = f[0] == '1';
    f += 2;
    bool has_rssi = false, neg = false;
    int rssi = 0;
    if (*f == '-') { neg = true; f++; }
    for (; *f >= '0' && *f <= '9'; f++) { rssi = rssi * 10 + (*f - '0'); has_rssi = true; if (rssi > 127) return; }
    if (*f != ',' || (neg && !has_rssi)) return;
    char name[sizeof devs[0].d.name];
    copy_name(name, sizeof name, f + 1);

    dev_t *d = NULL;
    for (int i = 0; i < n_devs; i++) if (!memcmp(devs[i].mac, mac, 6)) d = &devs[i];
    if (!d) {
        if (n_devs == MAX_DEVS) return;                /* no caben mas en la lista */
        d = &devs[n_devs++];
        memset(d, 0, sizeof *d);
        memcpy(d->mac, mac, 6);
        revision++;
    }
    /* solo se redibuja por lo que cambia la lista (no por la senal, que baila) */
    if (strcmp(d->d.name, name) || d->d.known != known || (has_rssi && !d->d.has_rssi)) revision++;
    strcpy(d->d.name, name);
    d->d.known = known;
    if (has_rssi) { d->d.has_rssi = true; d->d.rssi = (int8_t)(neg ? -rssi : rssi); }
}

static bool number(const char **s, uint32_t *v, char end)   /* digitos hasta 'end' (que se salta) */
{
    const char *p = *s;
    uint32_t x = 0;
    if (*p < '0' || *p > '9') return false;
    for (; *p >= '0' && *p <= '9'; p++) { if (x > 400000000u) return false; x = x * 10 + (uint32_t)(*p - '0'); }
    if (*p != end) return false;
    *s = end ? p + 1 : p;
    *v = x;
    return true;
}

static void on_progress(const char *f)                 /* "<n>,<limite>,<seg>,<fin>" */
{
    uint32_t n, limit, pos, ended;
    if (!number(&f, &n, ',') || !number(&f, &limit, ',') || !number(&f, &pos, ',') || !number(&f, &ended, 0)) return;
    if (ended > 1) return;
    audio_progress((int)n, limit, pos, ended == 1);
}

static void on_line(char *l, int n)                    /* l[0] == '$' */
{
    if (n < 5 || l[n - 3] != '*') return;
    int a = hex(l[n - 2]), b = hex(l[n - 1]);
    if (a < 0 || b < 0) return;
    uint8_t x = 0;
    for (int i = 1; i < n - 3; i++) x ^= (uint8_t)l[i];
    if (x != (a << 4 | b)) return;
    l[n - 3] = 0;
    if (l[2] != ',') return;
    if (l[1] == 'S') on_state(l + 3);
    else if (l[1] == 'D') on_device(l + 3);
    else if (l[1] == 'P') on_progress(l + 3);
}

/* "$" + body + "*XX\n" en m; devuelve la longitud. body: "F", "X", "K,<mac>"... */
static int frame(char *m, const char *body)
{
    static const char H[] = "0123456789ABCDEF";
    int n = 0;
    uint8_t x = 0;
    m[n++] = '$';
    for (; *body; body++) { m[n++] = *body; x ^= (uint8_t)*body; }
    m[n++] = '*'; m[n++] = H[x >> 4]; m[n++] = H[x & 15]; m[n++] = '\n';
    return n;
}
static bool send(const char *body)
{
    char m[40];
    return usb_bridge_inject((const uint8_t *)m, frame(m, body));
}

static bool host_quiet(void) { return board_ms - last_host_ms >= HOST_QUIET_MS; }   /* el PC no esta usando el puente */

/* ---------------------------------------------------------------- para el audio (model_board.c) */
bool bt_audio_ready(void) { return state == BT_CONNECTED && alive && host_quiet(); }
bool bt_audio_cmd(const char *body) { return bt_audio_ready() && strlen(body) < 30 && send(body); }
bool bt_audio_data(const uint8_t *p, int n)            /* "$M,<n>*XX\n" y los n bytes, de una vez */
{
    static uint8_t m[16 + 512];
    if (!bt_audio_ready() || n < 1 || n > 512) return false;
    char body[8] = "M,";
    int k = 2;
    if (n >= 100) body[k++] = (char)('0' + n / 100);
    if (n >= 10) body[k++] = (char)('0' + n / 10 % 10);
    body[k++] = (char)('0' + n % 10);
    body[k] = 0;
    int h = frame((char *)m, body);
    memcpy(m + h, p, n);
    return usb_bridge_inject(m, h + n);
}

static void esp_power(bool on)
{
    pin_set(GPIOC, 0, on);                             /* EN */
    esp_on = on;
    alive = false;
    last_s_ms = board_ms;                              /* al encender: plazo para que conteste */
}

/* una orden del usuario: se ensena ya su efecto y se manda en cuanto el ESP32 este despierto (bt_poll) */
static void request(int what, bt_state_t shows)
{
    pending = what;
    if (!esp_on) esp_power(true);
    state = shows;
    revision++;
}

/* ---------------------------------------------------------------- model.h */
void bt_scan(void)
{
    n_devs = 0;                                        /* los ya emparejados vuelven solos con el siguiente $D */
    target[0] = 0;
    request(PEND_SCAN, BT_SCANNING);
}

void bt_connect(int i)
{
    if (i < 0 || i >= n_devs) return;
    memcpy(pending_mac, devs[i].mac, 6);
    strcpy(target, devs[i].d.name);
    request(PEND_CONNECT, BT_CONNECTING);
}

void bt_set_volume(int v)
{
    if (v < 0 || v > 100 || v == volume) return;
    volume = (uint8_t)v;
    volume_dirty = true;
}

void bt_disconnect(void)
{
    if (alive && host_quiet()) send("X");
}

/* ---------------------------------------------------------------- */
void bt_init(void)
{
    last_host_ms = board_ms - IDLE_OFF_MS;             /* el PC aun no ha usado el puente */
    last_s_ms = idle_since = board_ms;
    volume = player_get()->volume;
    volume_dirty = true;
    usb_bridge_set_baud(ESP_BAUD);
    usb_bridge_rx_tap = rx_tap;
}

void bt_poll(void)
{
    static char line[160];
    static int len;
    static bool skip;                                  /* linea demasiado larga: tirar hasta el salto */
    while (rx_t != rx_h) {
        char c = (char)rx[rx_t];
        rx_t = (rx_t + 1) & (RXN - 1);
        if (c == '\n') {
            if (!skip && len && line[0] == '$') on_line(line, len);
            len = 0; skip = false;
        } else if (c == '\r') {
        } else if (len < (int)sizeof line - 1) line[len++] = c;
        else skip = true;
    }

    uint32_t hb = usb_bridge_host_bytes;
    if (hb != host_bytes_seen) { host_bytes_seen = hb; last_host_ms = board_ms; }

    /* la orden pendiente, cuando el ESP32 contesta y el PC no esta usando el puente (esptool grabando el ESP32) */
    if (pending != PEND_NONE && alive && host_quiet()) {
        bt_state_t shows = BT_SCANNING;
        if (pending == PEND_SCAN) send("F");
        else {
            static const char H[] = "0123456789ABCDEF";
            char b[16] = "K,";
            for (int k = 0; k < 6; k++) { b[2 + 2 * k] = H[pending_mac[k] >> 4]; b[3 + 2 * k] = H[pending_mac[k] & 15]; }
            b[14] = 0;
            send(b);
            shows = BT_CONNECTING;
        }
        pending = PEND_NONE;
        if (state != shows) { state = shows; revision++; }   /* hasta que llegue su $S */
    }

    /* el volumen: como mucho una orden cada 60 ms (al arrastrar la barra cambia sin parar) */
    if (volume_dirty && alive && host_quiet() && board_ms - volume_ms >= 60) {
        char b[8] = "V,";
        int n = 2;
        if (volume >= 100) b[n++] = '1';
        if (volume >= 10) b[n++] = (char)('0' + volume / 10 % 10);
        b[n++] = (char)('0' + volume % 10);
        b[n] = 0;
        send(b);
        volume_dirty = false;
        volume_ms = board_ms;
    }

    if (esp_on && board_ms - last_s_ms >= ALIVE_MS) {  /* encendido y callado: no responde */
        alive = false;
        pending = PEND_NONE;
        if (state != BT_UNAVAILABLE) { state = BT_UNAVAILABLE; target[0] = 0; n_devs = 0; revision++; }
        /* esptool deja el puente a 460800 y el ESP32 habla a 115200: si el PC ya no lo usa, volver a 115200 */
        if (usb_bridge_baud() != ESP_BAUD && board_ms - last_host_ms >= ALIVE_MS) usb_bridge_set_baud(ESP_BAUD);
        last_s_ms = board_ms - ALIVE_MS;               /* que la resta no de la vuelta al cabo de 49 dias */
    }

    /* a dormir si no se usa: ni cascos, ni busqueda, ni orden pendiente (y tampoco si no responde) */
    bool unused = pending == PEND_NONE && (state == BT_IDLE || state == BT_UNAVAILABLE);
    if (!unused || !esp_on) idle_since = board_ms;
    else if (board_ms - idle_since >= IDLE_OFF_MS && board_ms - last_host_ms >= IDLE_OFF_MS) esp_power(false);
}
