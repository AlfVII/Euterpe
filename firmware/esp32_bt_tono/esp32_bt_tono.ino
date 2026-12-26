// Euterpe - Bluetooth y audio del reproductor (ESP32, A2DP source). Hace lo que le manda el STM32 por el UART0 (921600),
// que es tambien el que el STM32 pasa por USB a /dev/ttyACM0: busca cascos, le dice cuales ve, se conecta a los que
// elija y vuelve a conectarse al arrancar a los ultimos. La musica le llega como MP3 tal cual (el STM32 lee el fichero
// de la microSD y lo manda a trozos); aqui se decodifica (minimp3) y se manda a los cascos a 44100 Hz.
//
// Protocolo (descrito en firmware/player/bt.c): lineas "$...*XX" (XX = XOR en hexadecimal de lo que hay entre '$' y '*').
//   ESP32 -> STM32   $S,<estado>,<mac>,<nombre>            estado: 0 parado, 1 buscando, 2 conectando, 3 conectado
//                    $D,<mac>,<conocido>,<rssi>,<nombre>   unos cascos vistos, o los ultimos emparejados
//                    $P,<n>,<limite>,<seg>,<fin>           musica: bytes del envio n que admite en total, segundo, fin
//   STM32 -> ESP32   $F buscar      $K,<mac> conectar      $X desconectar / dejar de buscar      $V,<0-100> volumen
//                    $N,<n>,<seg>,<suena> cancion nueva    $M,<len> + len bytes de MP3    $E fin del fichero
//                    $A,<0|1> pausa/sigue                  $Q parar
// Las demas lineas ("[BT] ...", "[EUTERPE] ...") son para personas y el STM32 las ignora.
// Bibliotecas: ESP32-A2DP (pschatzmann) y minimp3 (lieff, CC0, minimp3.h en esta carpeta).  Compilar/grabar: ver Makefile.
#include "BluetoothA2DPSource.h"
#include <Preferences.h>

enum State : uint8_t { ST_IDLE = 0, ST_SCANNING = 1, ST_CONNECTING = 2, ST_CONNECTED = 3 };   // el <estado> de $S
#define SCAN_MS 90000                              // una busqueda dura esto si no se elige nada
#define NAME_MAX 64                                // los nombres mas largos se cortan (el STM32 guarda 31 bytes)
struct Dev { esp_bd_addr_t mac; char name[NAME_MAX + 1]; };   // unos cascos

/* La biblioteca esta pensada para "busca y conectate al primero": al arrancar busca sin parar y, en cuanto pierde (o no
 * consigue) una conexion, no vuelve a buscar nunca. Esta clase le quita esas dos costumbres: solo busca cuando se le
 * pide y se conecta a la direccion que se le diga. */
class Source : public BluetoothA2DPSource {
public:
    volatile bool scan_wanted = false;

    State state()
    {
        APP_AV_STATE s = s_a2d_state;
        if (s == APP_AV_STATE_CONNECTED) return ST_CONNECTED;
        if (s == APP_AV_STATE_DISCOVERED || s == APP_AV_STATE_CONNECTING) return ST_CONNECTING;
        if (scan_wanted) return ST_SCANNING;
        return ST_IDLE;
    }
    /* se puede conectar ya: parado, o buscando con la busqueda en marcha (se corta y conecta). La biblioteca empieza
       siempre con una busqueda, unos 10 s despues de arrancar: hasta entonces hay que esperar. */
    bool can_connect()
    {
        return s_a2d_state == APP_AV_STATE_UNCONNECTED || (s_a2d_state == APP_AV_STATE_DISCOVERING && discovery_active);
    }

    void scan(bool on)
    {
        if (on && state() >= ST_CONNECTING) return;
        scan_wanted = on;
        if (on) {
            if (s_a2d_state == APP_AV_STATE_UNCONNECTED) {
                s_a2d_state = APP_AV_STATE_DISCOVERING;
                esp_bt_gap_start_discovery(ESP_BT_INQ_MODE_GENERAL_INQUIRY, 10, 0);
            }                                      // si ya esta buscando (o arrancando), sigue sola
        } else if (discovery_active) esp_bt_gap_cancel_discovery();
    }

    bool connect_addr(esp_bd_addr_t mac)
    {
        if (!can_connect()) return false;
        scan_wanted = false;
        memcpy(peer_bd_addr, mac, ESP_BD_ADDR_LEN);
        set_last_connection(mac);                  // disconnect() corta con esta direccion
        if (discovery_active) {                    // se conecta al parar la busqueda (app_gap_callback)
            s_a2d_state = APP_AV_STATE_DISCOVERED;
            esp_bt_gap_cancel_discovery();
        } else {
            s_a2d_state = APP_AV_STATE_CONNECTING;
            esp_a2d_connect(peer_bd_addr);
        }
        return true;
    }

protected:
    void app_gap_callback(esp_bt_gap_cb_event_t event, esp_bt_gap_cb_param_t *param) override
    {
        if (event == ESP_BT_GAP_DISC_STATE_CHANGED_EVT && param->disc_st_chg.state == ESP_BT_GAP_DISCOVERY_STOPPED
            && s_a2d_state != APP_AV_STATE_DISCOVERED && !scan_wanted) {
            discovery_active = false;              // la biblioteca volveria a buscar; aqui se queda parada
            if (s_a2d_state == APP_AV_STATE_DISCOVERING) s_a2d_state = APP_AV_STATE_UNCONNECTED;
            return;
        }
        BluetoothA2DPSource::app_gap_callback(event, param);
    }
};
Source a2dp;
Preferences prefs;

/* ---------------------------------------------------------------- musica: MP3 -> PCM -> cascos */
#define MINIMP3_IMPLEMENTATION
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#include "minimp3.h"
SET_LOOP_TASK_STACK_SIZE(24 * 1024);               // mp3dec_decode_frame usa unos 17 KB de pila

#define IN_CAP (16 * 1024)                         // MP3 sin decodificar (0,4 s a 320 kbit/s). La memoria va justa:
                                                   // con el Bluetooth en marcha quedan libres unos 130 KB en total
#define IN_MARGIN 1024                             // hueco que no se ofrece al STM32
#define JUNK_KEEP 4096                             // al saltar basura se guarda esta cola (un bloque mide hasta 2304 bytes)
#define PCM_CAP 8192                               // muestras estereo decodificadas (186 ms); potencia de 2
#define PCM_PRIME 3072                             // tras quedarse sin audio no se vuelve a sonar hasta tener esto (70 ms)
#define OUT_HZ 44100
static uint8_t *in_buf;                            // solo lo toca loop()
static uint32_t in_rd = 0, in_wr = 0;
static int16_t *pcm;                               // anillo: escribe loop(), lee la tarea Bluetooth (get_frames)
static volatile uint32_t pcm_head = 0, pcm_tail = 0;
static portMUX_TYPE pcm_mux = portMUX_INITIALIZER_UNLOCKED;
static mp3dec_t dec;
static mp3d_sample_t frame_pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];

static volatile bool stream_on = false, stream_playing = false;
static bool stream_eof = false;                    // el STM32 ya ha mandado todo el fichero ($E)
static uint32_t stream_seq = 0, stream_start_s = 0, stream_received = 0, stream_dropped = 0;
static volatile uint32_t frames_played = 0;        // muestras de esta cancion que ya han salido hacia los cascos
static volatile bool primed = false;               // hay audio de sobra para empezar (o seguir) sin cortes
static volatile uint32_t underruns = 0;            // veces que los cascos pidieron audio y no habia
static int held_n = 0, held_ch = 0, held_hz = 0;   // bloque decodificado (frame_pcm) que aun no cabia en el anillo
static uint32_t rs_phase = 0;                      // remuestreo: posicion (16.16) dentro del bloque que viene
static int16_t rs_prev_l = 0, rs_prev_r = 0;

static uint32_t pcm_count() { return (pcm_head - pcm_tail) & (PCM_CAP - 1); }
static uint32_t pcm_free() { return PCM_CAP - 1 - pcm_count(); }
static void pcm_put(int16_t l, int16_t r)          // el que llama ha comprobado que cabe
{
    uint32_t h = pcm_head;
    pcm[2 * h] = l; pcm[2 * h + 1] = r;
    pcm_head = (h + 1) & (PCM_CAP - 1);
}

static void stream_reset(bool on, uint32_t seq, uint32_t start_s, bool playing)
{
    portENTER_CRITICAL(&pcm_mux);
    stream_on = false;
    pcm_head = pcm_tail = 0;
    frames_played = 0;
    primed = false;
    portEXIT_CRITICAL(&pcm_mux);
    in_rd = in_wr = 0;
    mp3dec_init(&dec);
    rs_phase = 0; rs_prev_l = rs_prev_r = 0;
    held_n = 0;
    stream_eof = false;
    stream_seq = seq; stream_start_s = start_s; stream_received = 0; stream_dropped = 0;
    stream_playing = playing;
    stream_on = on;
}

/* bytes de MP3 que llegan del STM32 */
static void mp3_in(const uint8_t *p, uint32_t n)
{
    if (!stream_on) return;
    if (in_rd == in_wr) in_rd = in_wr = 0;
    if (in_wr + n > IN_CAP && in_rd) { memmove(in_buf, in_buf + in_rd, in_wr - in_rd); in_wr -= in_rd; in_rd = 0; }
    if (in_wr + n > IN_CAP) { stream_dropped += n; return; }   // el STM32 se ha pasado del limite: no deberia
    memcpy(in_buf + in_wr, p, n);
    in_wr += n;
    stream_received += n;
}
static uint32_t stream_limit()                     // bytes de este envio que se admiten en total
{
    uint32_t used = in_wr - in_rd;
    return stream_received + (used + IN_MARGIN < IN_CAP ? IN_CAP - IN_MARGIN - used : 0);
}

/* un bloque decodificado (n muestras por canal, a hz) al anillo, a 44100 Hz estereo. Cabe: lo comprueba decode() */
static void pcm_out(const int16_t *x, int n, int ch, int hz)
{
    if (hz == OUT_HZ) {
        for (int i = 0; i < n; i++) pcm_put(x[i * ch], x[i * ch + ch - 1]);
        return;
    }
    uint32_t step = (uint32_t)(((uint64_t)hz << 16) / OUT_HZ), pos = rs_phase;   // interpolacion lineal
    for (;;) {
        uint32_t i = pos >> 16;                    // entre la muestra i-1 (la anterior al bloque si i = 0) y la i
        if (i >= (uint32_t)n) break;
        int32_t f = pos & 0xFFFF;
        int32_t l0 = i ? x[(i - 1) * ch] : rs_prev_l, r0 = i ? x[(i - 1) * ch + ch - 1] : rs_prev_r;
        int32_t l1 = x[i * ch], r1 = x[i * ch + ch - 1];
        pcm_put((int16_t)(l0 + (int32_t)(((int64_t)(l1 - l0) * f) >> 16)),      /* 64 bits: la diferencia llega a 65535 */
                (int16_t)(r0 + (int32_t)(((int64_t)(r1 - r0) * f) >> 16)));
        pos += step;
    }
    rs_phase = pos - ((uint32_t)n << 16);
    rs_prev_l = x[(n - 1) * ch]; rs_prev_r = x[(n - 1) * ch + ch - 1];
}

/* decodifica mientras haya MP3 y quepa el resultado. Lo que ocupa un bloque en el anillo no se sabe hasta
 * decodificarlo (depende de su frecuencia), asi que el bloque decodificado espera en frame_pcm hasta que quepa. */
static void decode()
{
    while (stream_on) {
        if (held_n) {
            uint32_t need = (uint32_t)(((uint64_t)held_n * OUT_HZ + held_hz - 1) / held_hz) + 2;
            if (pcm_free() < need) break;
            pcm_out(frame_pcm, held_n, held_ch, held_hz);
            held_n = 0;
        }
        uint32_t avail = in_wr - in_rd;
        if (!avail || (avail < 4096 && !stream_eof)) break;      // esperar a tener un bloque entero
        mp3dec_frame_info_t info;
        int n = mp3dec_decode_frame(&dec, in_buf + in_rd, (int)avail, frame_pcm, &info);
        if (info.frame_bytes <= 0) {               // no hay un bloque entero en lo que queda
            if (stream_eof) in_rd = in_wr;         // fin del fichero: lo que sobra no es audio
            else if (avail >= 8192) in_rd += 1024;    // 8 KB sin un bloque valido: basura, saltarla
            break;
        }
        if (n == 0 && !stream_eof && (uint32_t)info.frame_bytes >= avail) {
            /* nada valido en todo lo que hay: minimp3 lo da todo por basura, pero el final puede ser el principio del
               primer bloque de audio (no lo acepta hasta ver la cabecera del siguiente). Se guarda la cola y se
               vuelve a mirar cuando llegue mas; si no, tras una etiqueta grande se perdia el arranque de la cancion */
            if (avail > JUNK_KEEP) in_rd += avail - JUNK_KEEP;
            break;
        }
        in_rd += (uint32_t)info.frame_bytes;
        if (n > 0 && info.channels >= 1 && info.hz >= 8000) { held_n = n; held_ch = info.channels; held_hz = info.hz; }
    }
    if (!primed && (pcm_count() >= PCM_PRIME || (stream_eof && in_rd == in_wr && !held_n))) primed = true;
}
static bool stream_ended() { return stream_on && stream_eof && in_rd == in_wr && !held_n && pcm_count() == 0; }

/* la biblioteca pide n muestras estereo: las de la cancion, y silencio lo que falte */
int32_t get_frames(Frame *frame, int32_t n)
{
    int32_t got = 0;
    portENTER_CRITICAL(&pcm_mux);
    if (stream_on && stream_playing && primed) {
        uint32_t t = pcm_tail, c = (pcm_head - t) & (PCM_CAP - 1);
        if (c < (uint32_t)n) { primed = false; underruns++; }      // se acabo: esperar a tener otra vez de sobra
        got = c < (uint32_t)n ? (int32_t)c : n;
        for (int32_t i = 0; i < got; i++) {
            frame[i].channel1 = pcm[2 * t]; frame[i].channel2 = pcm[2 * t + 1];
            t = (t + 1) & (PCM_CAP - 1);
        }
        pcm_tail = t;
        frames_played += (uint32_t)got;
    }
    portEXIT_CRITICAL(&pcm_mux);
    for (int32_t i = got; i < n; i++) frame[i].channel1 = frame[i].channel2 = 0;
    return n;
}

/* ---------------------------------------------------------------- cascos vistos y ultimos emparejados */
static Dev seen[12];                               // nombre de cada direccion vista, para cuando se elija
static int n_seen = 0;
static Dev known, target;                          // los ultimos emparejados; a los que se conecta / esta conectado
static bool has_known = false, has_target = false;
static bool connect_pending = false;               // conectar a target en cuanto la biblioteca pueda (can_connect)
static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;   // seen[] se llena desde la tarea Bluetooth

static void set_name(char *dst, const char *src)   // sin saltos de linea y sin partir un caracter UTF-8
{
    size_t n = strlen(src);
    if (n > NAME_MAX) { n = NAME_MAX; while (n && ((uint8_t)src[n] & 0xC0) == 0x80) n--; }
    for (size_t i = 0; i < n; i++) dst[i] = (uint8_t)src[i] < 0x20 ? ' ' : src[i];
    dst[n] = 0;
}

/* ---------------------------------------------------------------- lineas del protocolo */
static void send_line(const char *body)            // "$" + body + "*XX\n" de una vez (escriben dos tareas)
{
    char m[160];
    uint8_t x = 0;
    for (const char *p = body; *p; p++) x ^= (uint8_t)*p;
    int n = snprintf(m, sizeof m, "$%s*%02X\n", body, x);
    if (n > 0 && n < (int)sizeof m) Serial.write((const uint8_t *)m, n);
}
static void mac_hex(char *dst, const uint8_t *mac)
{
    sprintf(dst, "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
}
static void send_state(State st)
{
    char b[128], m[13] = "";
    bool t = has_target && st >= ST_CONNECTING;
    if (t) mac_hex(m, target.mac);
    snprintf(b, sizeof b, "S,%u,%s,%s", (unsigned)st, m, t ? target.name : "");
    send_line(b);
}
static void send_device(const Dev &d, bool is_known, bool has_rssi, int rssi)
{
    char b[128], m[13], r[8] = "";
    mac_hex(m, d.mac);
    if (has_rssi) snprintf(r, sizeof r, "%d", rssi);
    snprintf(b, sizeof b, "D,%s,%u,%s,%s", m, is_known ? 1u : 0u, r, d.name);
    send_line(b);
}

/* la biblioteca llama aqui por cada altavoz/cascos que ve; devolver true = conectarse (eso lo decide connect_addr) */
bool on_device_seen(const char *name, esp_bd_addr_t addr, int rssi)
{
    if (!a2dp.scan_wanted) return false;
    Dev d;
    memcpy(d.mac, addr, ESP_BD_ADDR_LEN);
    set_name(d.name, name);
    portENTER_CRITICAL(&mux);
    int i = 0;
    while (i < n_seen && memcmp(seen[i].mac, addr, ESP_BD_ADDR_LEN)) i++;
    if (i == n_seen && n_seen < (int)(sizeof seen / sizeof seen[0])) n_seen++;
    if (i < n_seen) seen[i] = d;
    bool is_known = has_known && !memcmp(known.mac, addr, ESP_BD_ADDR_LEN);
    portEXIT_CRITICAL(&mux);
    send_device(d, is_known, true, rssi);
    return false;
}

void on_state(esp_a2d_connection_state_t state, void *)
{
    Serial.printf("[BT] conexion: %s\n", a2dp.to_str(state));
}

void on_audio_state(esp_a2d_audio_state_t state, void *)
{
    Serial.printf("[BT] audio: %s\n", a2dp.to_str(state));
}

/* ---------------------------------------------------------------- ordenes del STM32 */
static uint32_t scan_since = 0;

static void ask_connect(const Dev &d)              // se hace en loop(), cuando la biblioteca pueda
{
    target = d; has_target = true;
    connect_pending = true;
    Serial.printf("[BT] conectando a \"%s\"\n", d.name);
}

/* campos numericos separados por comas, exactamente n */
static bool numbers(const char *p, uint32_t *v, int n)
{
    for (int k = 0; k < n; k++) {
        if (*p < '0' || *p > '9') return false;
        uint32_t x = 0;
        for (; *p >= '0' && *p <= '9'; p++) { if (x > 100000000u) return false; x = x * 10 + (uint32_t)(*p - '0'); }
        if (*p != (k == n - 1 ? 0 : ',')) return false;
        p++;
        v[k] = x;
    }
    return true;
}

static uint32_t data_left = 0;                     // bytes de MP3 que vienen detras de un $M

static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

static void on_command(char *l, int n)             // l[0] == '$'
{
    if (n < 5 || l[n - 3] != '*') return;
    int a = hexv(l[n - 2]), b = hexv(l[n - 1]);
    if (a < 0 || b < 0) return;
    uint8_t x = 0;
    for (int i = 1; i < n - 3; i++) x ^= (uint8_t)l[i];
    if (x != (a << 4 | b)) return;
    l[n - 3] = 0;
    switch (l[1]) {
    case 'F':
        if (l[2]) return;
        portENTER_CRITICAL(&mux); n_seen = 0; portEXIT_CRITICAL(&mux);
        connect_pending = false;
        a2dp.scan(true);
        scan_since = millis();
        break;
    case 'X':
        if (l[2]) return;
        connect_pending = false;
        if (a2dp.state() == ST_CONNECTED) a2dp.disconnect();
        a2dp.scan(false);
        break;
    case 'N': {                                    // cancion nueva: <n>,<segundo>,<suena>
        uint32_t v[3];
        if (l[2] != ',' || !numbers(l + 3, v, 3) || v[2] > 1) return;
        stream_reset(true, v[0], v[1], v[2] == 1);
        break;
    }
    case 'M': {                                    // detras vienen <len> bytes de MP3
        uint32_t v[1];
        if (l[2] != ',' || !numbers(l + 3, v, 1) || v[0] < 1 || v[0] > 512) return;
        data_left = v[0];
        break;
    }
    case 'E':
        if (l[2]) return;
        stream_eof = true;
        break;
    case 'A': {
        uint32_t v[1];
        if (l[2] != ',' || !numbers(l + 3, v, 1) || v[0] > 1) return;
        stream_playing = v[0] == 1;
        break;
    }
    case 'Q':
        if (l[2]) return;
        stream_reset(false, 0, 0, false);
        break;
    case 'V': {                                    // 0-100 -> 0-127 de la biblioteca (lo aplica al audio que manda)
        if (l[2] != ',' || !l[3]) return;
        int v = 0;
        for (const char *p = l + 3; *p; p++) {
            if (*p < '0' || *p > '9' || (v = v * 10 + (*p - '0')) > 100) return;
        }
        a2dp.set_volume((uint8_t)((v * 127 + 50) / 100));
        Serial.printf("[BT] volumen %d\n", v);
        break;
    }
    case 'K': {
        if (l[2] != ',' || strlen(l + 3) != 12) return;
        esp_bd_addr_t mac;
        for (int i = 0; i < 6; i++) {
            int h = hexv(l[3 + 2 * i]), lo = hexv(l[4 + 2 * i]);
            if (h < 0 || lo < 0) return;
            mac[i] = (uint8_t)(h << 4 | lo);
        }
        if (a2dp.state() >= ST_CONNECTING) return; // ya hay una conexion en marcha
        Dev d;
        bool found = false;
        portENTER_CRITICAL(&mux);
        for (int i = 0; i < n_seen; i++) if (!memcmp(seen[i].mac, mac, ESP_BD_ADDR_LEN)) { d = seen[i]; found = true; }
        portEXIT_CRITICAL(&mux);
        if (!found && has_known && !memcmp(known.mac, mac, ESP_BD_ADDR_LEN)) { d = known; found = true; }
        if (!found) return;                        // una direccion que no se le ha ofrecido al STM32
        ask_connect(d);
        break;
    }
    }
}

static void read_commands()
{
    static char line[64];
    static int len = 0;
    static bool skip = false;
    for (;;) {
        if (data_left) {                           // el MP3 de un $M, tal cual
            uint8_t b[512];
            int n = Serial.available();
            if (n <= 0) break;
            if ((uint32_t)n > data_left) n = (int)data_left;
            n = (int)Serial.readBytes(b, (size_t)n);
            if (n <= 0) break;
            mp3_in(b, (uint32_t)n);
            data_left -= (uint32_t)n;
            continue;
        }
        if (!Serial.available()) break;
        char c = (char)Serial.read();
        if (c == '\n') {
            if (!skip && len && line[0] == '$') on_command(line, len);
            len = 0; skip = false;
        } else if (c == '\r') {
        } else if (len < (int)sizeof line - 1) line[len++] = c;
        else skip = true;
    }
}

void setup()
{
    Serial.setRxBufferSize(4096);                  // a 921600 llegan hasta 92 KB/s mientras se decodifica
    Serial.begin(921600);
    delay(200);
    in_buf = (uint8_t *)malloc(IN_CAP);
    pcm = (int16_t *)malloc(PCM_CAP * 2 * sizeof(int16_t));
    if (!in_buf || !pcm) {                         // sin esto no hay musica: decirlo y no seguir
        for (;;) {
            Serial.printf("[EUTERPE] sin memoria para el audio (libre %u, mayor bloque %u)\n",
                          (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
            delay(2000);
        }
    }
    Serial.printf("[EUTERPE] memoria libre %u, mayor bloque %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
    mp3dec_init(&dec);
    Serial.println("\n[EUTERPE] Bluetooth: esperando ordenes del reproductor");
    prefs.begin("euterpe", false);
    if (prefs.getBytesLength("mac") == ESP_BD_ADDR_LEN && prefs.isKey("name")) {
        prefs.getBytes("mac", known.mac, ESP_BD_ADDR_LEN);
        set_name(known.name, prefs.getString("name").c_str());
        has_known = true;
        ask_connect(known);                        // al arrancar, un intento con los ultimos cascos
    }
    a2dp.set_valid_cod_service(ESP_BT_COD_SRVC_RENDERING);   // solo cascos/altavoces (no moviles: TELEPHONY)
    a2dp.set_ssid_callback(on_device_seen);
    a2dp.set_on_connection_state_changed(on_state);
    a2dp.set_on_audio_state_changed(on_audio_state);
    a2dp.set_auto_reconnect(false);                // la reconexion la lleva este programa
    a2dp.set_data_callback_in_frames(get_frames);
    a2dp.set_volume(60);
    a2dp.start();
}

void loop()
{
    static State shown = ST_IDLE;
    static bool said = false;                      // el primer $S, nada mas arrancar: el STM32 lo espera para mandar
    static uint32_t t_state = 0, t_log = 0, t_prog = 0;
    delay(2);
    read_commands();
    decode();
    uint32_t now = millis();
    if (stream_on && now - t_prog >= 100) {        // por donde va la cancion y cuanto mas MP3 se admite
        t_prog = now;
        char b[64];
        snprintf(b, sizeof b, "P,%lu,%lu,%lu,%u", (unsigned long)stream_seq, (unsigned long)stream_limit(),
                 (unsigned long)(stream_start_s + frames_played / OUT_HZ), stream_ended() ? 1u : 0u);
        send_line(b);
    }

    if (connect_pending && a2dp.can_connect()) {
        connect_pending = false;
        a2dp.connect_addr(target.mac);
    }
    if (a2dp.scan_wanted && now - scan_since >= SCAN_MS) a2dp.scan(false);

    State st = connect_pending ? ST_CONNECTING : a2dp.state();
    if (st == ST_CONNECTED && has_target && (!has_known || memcmp(known.mac, target.mac, ESP_BD_ADDR_LEN)
                                             || strcmp(known.name, target.name))) {
        known = target; has_known = true;          // recordarlos para la proxima vez
        prefs.putBytes("mac", known.mac, ESP_BD_ADDR_LEN);
        prefs.putString("name", known.name);
    }
    if (!said || st != shown || now - t_state >= 2000) {
        said = true; shown = st; t_state = now;
        send_state(st);
        if (has_known) send_device(known, true, false, 0);
    }
    if (now - t_log >= 2000) {
        t_log = now;
        static const char *const names[] = { "parado", "buscando", "conectando", "conectado" };
        if (stream_on) Serial.printf("[EUTERPE] %lu s, %s, cancion %lu: %s, segundo %lu, MP3 %lu bytes (perdidos %lu), en cola %lu + %lu, cortes %lu, libre %u\n",
                                     (unsigned long)(now / 1000), names[st], (unsigned long)stream_seq,
                                     stream_playing ? "suena" : "pausa", (unsigned long)(stream_start_s + frames_played / OUT_HZ),
                                     (unsigned long)stream_received, (unsigned long)stream_dropped,
                                     (unsigned long)(in_wr - in_rd), (unsigned long)pcm_count(), (unsigned long)underruns,
                                     (unsigned)ESP.getFreeHeap());
        else Serial.printf("[EUTERPE] %lu s, %s, sin cancion, memoria libre %u\n", (unsigned long)(now / 1000), names[st],
                           (unsigned)ESP.getFreeHeap());
    }
}
