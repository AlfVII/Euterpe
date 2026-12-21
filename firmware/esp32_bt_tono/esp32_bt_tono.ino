// Euterpe - prueba de Bluetooth del ESP32: se conecta (A2DP source) a los primeros cascos/altavoz que
// encuentre en modo emparejamiento y les envia el audio de demo_audio.h en bucle (izquierda/derecha + Jingle Bells). Escribe el estado por UART0
// (115200), que el STM32 pasa por USB a /dev/ttyACM0.
// Biblioteca: ESP32-A2DP (pschatzmann).  Compilar/grabar: ver Makefile.
#include "BluetoothA2DPSource.h"

BluetoothA2DPSource a2dp;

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

bool accept_device(const char *name, esp_bd_addr_t addr, int rssi)
{
    Serial.printf("[BT] encontrado \"%s\" %02X:%02X:%02X:%02X:%02X:%02X RSSI %d -> conectando\n",
                  name, addr[0], addr[1], addr[2], addr[3], addr[4], addr[5], rssi);
    return true;                                   // el primero que encuentre
}

void on_state(esp_a2d_connection_state_t state, void *)
{
    Serial.printf("[BT] conexion: %s\n", a2dp.to_str(state));
}

void on_audio_state(esp_a2d_audio_state_t state, void *)
{
    Serial.printf("[BT] audio: %s\n", a2dp.to_str(state));
}

void setup()
{
    Serial.begin(115200);
    delay(200);
    Serial.println("\n[EUTERPE] prueba BT: buscando cascos en modo emparejamiento...");
    a2dp.set_valid_cod_service(ESP_BT_COD_SRVC_RENDERING);   // solo cascos/altavoces (no moviles: TELEPHONY)
    a2dp.set_ssid_callback(accept_device);
    a2dp.set_on_connection_state_changed(on_state);
    a2dp.set_on_audio_state_changed(on_audio_state);
    a2dp.set_auto_reconnect(false);
    a2dp.set_data_callback_in_frames(get_frames);
    a2dp.set_volume(60);
    a2dp.start();                                  // sin nombre: decide accept_device()
}

void loop()
{
    static uint32_t last = 0;
    delay(2000);
    uint32_t f = frames_sent;
    Serial.printf("[EUTERPE] %lu s, conectado: %s, muestras enviadas: %lu (+%lu)\n",
                  (unsigned long)(millis() / 1000), a2dp.is_connected() ? "si" : "no",
                  (unsigned long)f, (unsigned long)(f - last));
    last = f;
}
