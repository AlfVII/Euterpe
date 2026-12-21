"""Genera demo_audio.h: audio de prueba sintetizado (sin derechos de terceros) para el ESP32.
  1. prueba de canales: 3 pitidos solo IZQUIERDA, 3 solo DERECHA, 3 en las dos.
  2. Jingle Bells (James Lord Pierpont, 1857, dominio publico), estribillo dos veces: melodia tipo piano,
     bajo, acordes y cascabeles, en estereo.
Formato: IMA ADPCM estereo a 22050 Hz (un byte por muestra estereo: nibble bajo = izquierda, alto = derecha),
estado inicial (0, 0) en los dos canales. El ESP32 lo decodifica y lo sube a 44,1 kHz.
Uso: python3 gen_demo.py [--wav demo.wav]"""
import sys, numpy as np

SR = 22050
rng = np.random.default_rng(1857)

def env(n, attack=0.005, decay=0.6):
    t = np.arange(n) / SR
    return np.minimum(t / attack, 1.0) * np.exp(-t / decay)

def tone(freq, dur, partials=((1, 1.0), (2, 0.45), (3, 0.2), (4, 0.08)), decay=0.6):
    n = int(dur * SR); t = np.arange(n) / SR
    s = sum(a * np.sin(2 * np.pi * freq * k * t) * np.exp(-t * (k - 1) * 2.5) for k, a in partials)
    return s * env(n, decay=decay)

def bell(dur=0.12):
    n = int(dur * SR)
    noise = rng.standard_normal(n)
    hi = np.diff(noise, prepend=0)                     # paso alto: chasquido metalico
    t = np.arange(n) / SR
    ring = sum(np.sin(2 * np.pi * f * t) for f in (5200, 6900, 8100)) * 0.3
    return (hi * 0.5 + ring) * np.exp(-t / 0.04)

def hz(name):
    names = {'C': -9, 'D': -7, 'E': -5, 'F': -4, 'G': -2, 'A': 0, 'B': 2}
    semis = names[name[0]] + (1 if '#' in name else 0) + 12 * (int(name[-1]) - 4)
    return 440.0 * 2 ** (semis / 12)

def mix(buf, x, start, pan):                         # pan: -1 izquierda .. +1 derecha
    i = int(start * SR); x = x[: max(0, len(buf) - i)]
    gl, gr = np.cos((pan + 1) * np.pi / 4), np.sin((pan + 1) * np.pi / 4)
    buf[i:i + len(x), 0] += x * gl
    buf[i:i + len(x), 1] += x * gr

# ---------------------------------------------------------------- 1. prueba de canales
lr = np.zeros((int(6.5 * SR), 2))
for k, pan in enumerate([-1, -1, -1, 1, 1, 1, 0, 0, 0]):
    b = tone(880 if pan <= 0 else 1046.5, 0.35, partials=((1, 1.0),), decay=0.25)
    t0 = k * 0.45 + (0.5 if k >= 3 else 0) + (0.5 if k >= 6 else 0)
    if pan == 0:
        mix(lr, tone(987.8, 0.35, partials=((1, 1.0),), decay=0.25), t0, 0)
    else:
        mix(lr, b, t0, pan)

# ---------------------------------------------------------------- 2. Jingle Bells (estribillo)
BPM = 132; BEAT = 60 / BPM
melody = [  # (nota, pulsos)
    ('E', 1), ('E', 1), ('E', 2), ('E', 1), ('E', 1), ('E', 2), ('E', 1), ('G', 1), ('C', 1.5), ('D', .5), ('E', 4),
    ('F', 1), ('F', 1), ('F', 1.5), ('F', .5), ('F', 1), ('E', 1), ('E', 1), ('E', .5), ('E', .5),
    ('E', 1), ('D', 1), ('D', 1), ('E', 1), ('D', 2), ('G', 2),
    ('E', 1), ('E', 1), ('E', 2), ('E', 1), ('E', 1), ('E', 2), ('E', 1), ('G', 1), ('C', 1.5), ('D', .5), ('E', 4),
    ('F', 1), ('F', 1), ('F', 1), ('F', 1), ('F', 1), ('E', 1), ('E', 1), ('E', .5), ('E', .5),
    ('G', 1), ('G', 1), ('F', 1), ('D', 1), ('C', 4),
]
octave = {'C': 5, 'D': 5, 'E': 5, 'F': 5, 'G': 5}
chords = ['C', 'C', 'C', 'C', 'F', 'C', 'G', 'G', 'C', 'C', 'C', 'C', 'F', 'C', 'G', 'C']   # un acorde por compas
triad = {'C': ('C4', 'E4', 'G4'), 'F': ('F3', 'A3', 'C4'), 'G': ('G3', 'B3', 'D4')}
bass = {'C': ('C3', 'G2'), 'F': ('F2', 'C3'), 'G': ('G2', 'D3')}
bars = len(chords)
assert abs(sum(d for _, d in melody) - 4 * bars) < 1e-9, sum(d for _, d in melody)

def chorus(up):
    out = np.zeros((int((4 * bars * BEAT + 2) * SR), 2))
    t = 0.0
    for name, beats in melody:
        f = hz(name + str(octave[name] + up))
        mix(out, 0.55 * tone(f, beats * BEAT + 0.4, decay=0.5 + 0.15 * beats), t, -0.25)
        t += beats * BEAT
    for b, ch in enumerate(chords):
        t0 = b * 4 * BEAT
        r1, r2 = bass[ch]
        mix(out, 0.5 * tone(hz(r1), 2 * BEAT, partials=((1, 1.0), (2, 0.3)), decay=0.5), t0, 0.1)
        mix(out, 0.5 * tone(hz(r2), 2 * BEAT, partials=((1, 1.0), (2, 0.3)), decay=0.5), t0 + 2 * BEAT, 0.1)
        for beat in (1, 3):
            for n in triad[ch]:
                mix(out, 0.16 * tone(hz(n), 0.8 * BEAT, decay=0.25), t0 + beat * BEAT, 0.55)
        for k in range(8):                                     # cascabeles en corcheas
            mix(out, (0.10 if k % 2 else 0.16) * bell(), t0 + k * BEAT / 2, 0.7 if k % 2 else -0.7)
    return out[: int(4 * bars * BEAT * SR)]

song = np.concatenate([lr, chorus(0), chorus(1), np.zeros((int(1.5 * SR), 2))])
song = song / np.max(np.abs(song)) * 0.7                       # pico a -3 dBFS
pcm = np.round(song * 32767).astype(np.int16)

# ---------------------------------------------------------------- IMA ADPCM
STEP = [7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88,
        97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658,
        724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660,
        4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818,
        18500, 20350, 22385, 24623, 27086, 29794, 32767]
IDX = [-1, -1, -1, -1, 2, 4, 6, 8]

def adpcm_encode(x):
    pred, idx, out = 0, 0, np.zeros(len(x), np.uint8)
    for i, s in enumerate(x.tolist()):
        step = STEP[idx]; diff = s - pred; code = 0
        if diff < 0: code = 8; diff = -diff
        delta = step >> 3
        if diff >= step: code |= 4; diff -= step; delta += step
        step >>= 1
        if diff >= step: code |= 2; diff -= step; delta += step
        step >>= 1
        if diff >= step: code |= 1; delta += step
        pred = max(-32768, min(32767, pred - delta if code & 8 else pred + delta))
        idx = max(0, min(88, idx + IDX[code & 7]))
        out[i] = code
    return out

def adpcm_decode(codes):                                       # igual que el decodificador del ESP32
    pred, idx, out = 0, 0, np.zeros(len(codes), np.int16)
    for i, code in enumerate(codes.tolist()):
        step = STEP[idx]; delta = step >> 3
        if code & 4: delta += step
        if code & 2: delta += step >> 1
        if code & 1: delta += step >> 2
        pred = max(-32768, min(32767, pred - delta if code & 8 else pred + delta))
        idx = max(0, min(88, idx + IDX[code & 7]))
        out[i] = pred
    return out

cl, cr = adpcm_encode(pcm[:, 0]), adpcm_encode(pcm[:, 1])
data = (cl | (cr << 4)).astype(np.uint8)
dec = np.stack([adpcm_decode(cl), adpcm_decode(cr)], axis=1)
snr = 10 * np.log10(np.sum(pcm.astype(float) ** 2) / np.sum((pcm.astype(float) - dec) ** 2))

with open('demo_audio.h', 'w') as f:
    f.write('// generado por gen_demo.py: IMA ADPCM estereo 22050 Hz, nibble bajo = L, alto = R\n')
    f.write('#pragma once\n#include <stdint.h>\n#define DEMO_RATE %d\n#define DEMO_LEN %d\n' % (SR, len(data)))
    f.write('static const uint8_t demo_audio[DEMO_LEN] = {\n')
    for i in range(0, len(data), 32):
        f.write(','.join(str(v) for v in data[i:i + 32].tolist()) + ',\n')
    f.write('};\n')
print('duracion %.1f s, %d bytes, SNR del ADPCM %.1f dB' % (len(data) / SR, len(data), snr))

if '--wav' in sys.argv:
    import wave
    w = wave.open(sys.argv[sys.argv.index('--wav') + 1], 'wb')
    w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes(dec.astype('<i2').tobytes()); w.close()
