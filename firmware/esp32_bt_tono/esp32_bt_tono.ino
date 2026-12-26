// Euterpe - Bluetooth del reproductor (ESP32, A2DP source). Hace lo que le manda el STM32 por el UART0 (115200), que es
// tambien el que el STM32 pasa por USB a /dev/ttyACM0: busca cascos, le dice cuales ve, se conecta a los que elija y
// vuelve a conectarse al arrancar a los ultimos. De momento el audio es el de demo_audio.h en bucle (izquierda/derecha
// + Jingle Bells), hasta que el STM32 mande la musica por I2S.
//
// Protocolo (descrito en firmware/player/bt.c): lineas "$...*XX" (XX = XOR en hexadecimal de lo que hay entre '$' y '*').
//   ESP32 -> STM32   $S,<estado>,<mac>,<nombre>            estado: 0 parado, 1 buscando, 2 conectando, 3 conectado
//                    $D,<mac>,<conocido>,<rssi>,<nombre>   unos cascos vistos, o los ultimos emparejados
//   STM32 -> ESP32   $F buscar      $K,<mac> conectar      $X desconectar / dejar de buscar      $V,<0-100> volumen
// Las demas lineas ("[BT] ...", "[EUTERPE] ...") son para personas y el STM32 las ignora.
// Biblioteca: ESP32-A2DP (pschatzmann).  Compilar/grabar: ver Makefile.
#include "BluetoothA2DPSource.h"
#include <Preferences.h>

enum State : uint8_t { ST_IDLE = 0, ST_SCANNING = 1, ST_CONNECTING = 2, ST_CONNECTED = 3 };   // el <estado> de $S
#define SCAN_MS 60000                              // una busqueda dura esto si no se elige nada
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

#include "demo_audio.h"                            // gen_demo.py: prueba izquierda/derecha + Jingle Bells

static volatile uint32_t frames_sent = 0;

/* IMA ADPCM (igual que adpcm_decode de gen_demo.py) */
static const int16_t STEP[89] = { 7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50,
    55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494,
    544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
    18500, 20350, 22385, 24623, 27086, 29794, 32767 };
static const int8_t IDX[8] = { -1, -1, -1, -1, 2, 4, 6, 8 };
struct Adpcm { int32_t pred = 0; int idx = 0; };
static int16_t adpcm(Adpcm &st, uint8_t code)
{
    int32_t step = STEP[st.idx], delta = step >> 3;
    if (code & 4) delta += step;
    if (code & 2) delta += step >> 1;
    if (code & 1) delta += step >> 2;
    st.pred += (code & 8) ? -delta : delta;
    if (st.pred > 32767) st.pred = 32767;
    if (st.pred < -32768) st.pred = -32768;
    st.idx += IDX[code & 7];
    if (st.idx < 0) st.idx = 0;
    if (st.idx > 88) st.idx = 88;
    return (int16_t)st.pred;
}

/* 22050 Hz -> 44100 Hz: cada muestra se repite con la media con la anterior (interpolacion lineal) */
int32_t get_frames(Frame *frame, int32_t n)
{
    static Adpcm l, r;
    static uint32_t pos = 0;
    static int16_t pl = 0, pr = 0, cl = 0, cr = 0;
    static bool half = false;
    for (int i = 0; i < n; i++) {
        if (!half) {
            if (pos >= DEMO_LEN) { pos = 0; l = Adpcm(); r = Adpcm(); }   // vuelve a empezar
            uint8_t b = demo_audio[pos++];
            pl = cl; pr = cr;
            cl = adpcm(l, b & 0xF); cr = adpcm(r, b >> 4);
            frame[i].channel1 = (int16_t)((pl + cl) / 2);
            frame[i].channel2 = (int16_t)((pr + cr) / 2);
        } else {
            frame[i].channel1 = cl;
            frame[i].channel2 = cr;
        }
        half = !half;
    }
    frames_sent += n;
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
    while (Serial.available()) {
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
    Serial.begin(115200);
    delay(200);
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
    static uint32_t t_state = 0, t_log = 0, last = 0;
    delay(20);
    read_commands();
    uint32_t now = millis();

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
        uint32_t f = frames_sent;
        static const char *const names[] = { "parado", "buscando", "conectando", "conectado" };
        Serial.printf("[EUTERPE] %lu s, %s, muestras enviadas: %lu (+%lu)\n",
                      (unsigned long)(now / 1000), names[st], (unsigned long)f, (unsigned long)(f - last));
        last = f;
    }
}
