# -*- coding: utf-8 -*-
"""Modelos 3D de la pantalla 2.8" (con una interfaz de ejemplo dibujada) y de la bateria LiPo 603450."""
import os, sys, math
import numpy as np
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wrl import box_mesh, write_wrl
from parts import DISPLAY, BATTERY

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '3d')
os.makedirs(OUT, exist_ok=True)

def B(x0, y0, z0, x1, y1, z1, col, tr=0.0, sh=0.3):
    v, f = box_mesh(x0, y0, z0, x1, y1, z1); return (v, f, col, tr, sh)

def prism(pts, z0, z1, col):
    """poligono convexo extruido"""
    n = len(pts); v = [(x, y, z0) for x, y in pts] + [(x, y, z1) for x, y in pts]
    f = []
    for i in range(1, n - 1):
        f += [[0, i + 1, i], [n, n + i, n + i + 1]]
    for i in range(n):
        j = (i + 1) % n; f += [[i, j, n + j], [i, n + j, n + i]]
    return (np.array(v), np.array(f), col, 0.0, 0.5)

def circle(cx, cy, r, z0, z1, col, n=24):
    return prism([(cx + r * math.cos(2 * math.pi * k / n), cy + r * math.sin(2 * math.pi * k / n)) for k in range(n)], z0, z1, col)

# ---- pantalla: modelo con origen en su centro, z=0 en la cara pegada a la PCB, +z hacia fuera
d = DISPLAY
w, h, t = d['w'], d['h'], d['t']
aw, ah = d['aa_w'], d['aa_h']
z = t
frame = [B(-w / 2, -h / 2, 0, w / 2, h / 2, t - 0.7, (0.75, 0.75, 0.78), 0, 0.6),           # marco metalico
         B(-w / 2, -h / 2, t - 0.7, w / 2, h / 2, t, (0.05, 0.05, 0.07), 0, 0.9)]            # cristal tactil negro
parts = [B(-aw / 2, -ah / 2, t, aw / 2, ah / 2, t + 0.02, (0.98, 0.90, 0.96), 0, 0.2)]       # area activa (fondo rosa palido)
zt = t + 0.02; zt2 = t + 0.05
# interfaz de ejemplo: cabecera, lista de carpetas, controles
parts.append(B(-aw / 2, ah / 2 - 7, zt, aw / 2, ah / 2, zt2, (0.70, 0.52, 0.90)))              # cabecera lila
for i, col in enumerate([(1.0, 0.62, 0.78), (0.55, 0.85, 0.80), (1.0, 0.85, 0.45)]):
    y = ah / 2 - 11 - i * 7
    parts.append(B(-aw / 2 + 3, y - 2.6, zt, -aw / 2 + 8, y + 2.6, zt2, col))                  # icono carpeta
    parts.append(B(-aw / 2 + 10, y - 0.8, zt, aw / 2 - 10, y + 0.8, zt2, (0.55, 0.50, 0.60)))  # texto
parts.append(B(-aw / 2 + 4, -ah / 2 + 12, zt, aw / 2 - 4, -ah / 2 + 13, zt2, (0.85, 0.80, 0.88)))  # barra progreso
parts.append(B(-aw / 2 + 4, -ah / 2 + 12, zt, -aw / 2 + 24, -ah / 2 + 13, zt + 0.06, (1.0, 0.45, 0.65)))
parts.append(circle(0, -ah / 2 + 5.5, 4.2, zt, zt2, (1.0, 0.45, 0.65)))                        # boton play
parts.append(prism([(-1.3, -ah / 2 + 3.4), (2.2, -ah / 2 + 5.5), (-1.3, -ah / 2 + 7.6)], zt2, zt2 + 0.05, (1, 1, 1)))
for sx in (-1, 1):
    parts.append(circle(sx * 12, -ah / 2 + 5.5, 3.0, zt, zt2, (0.70, 0.52, 0.90)))
# desplazar area activa + interfaz respecto al centro del panel
dx = d.get('aa_dx', 0.0)
parts = frame + [(np.asarray(v) + [dx, 0, 0], f, c, tr, sh) for (v, f, c, tr, sh) in parts]
# flex de la pantalla (sale por el lado derecho visto de frente; en el modelo -x tras el espejado de la cara inferior)
parts.append(B(w / 2 - 0.5, -6, 0.3, w / 2 + 3.2, 6, 0.42, (0.85, 0.55, 0.15)))
write_wrl(os.path.join(OUT, 'pantalla_2p8.wrl'), parts)

# ---- bateria (z=0 en la cara superior de la PCB + gap aplicado en el offset)
b = BATTERY
bw, bh, bt = b['w'], b['h'], b['t']
parts = [B(-bw / 2, -bh / 2, 0, bw / 2, bh / 2, bt, (0.80, 0.82, 0.86), 0, 0.8),
         B(-bw / 2 + 4, -bh / 2 + 4, bt, bw / 2 - 4, bh / 2 - 4, bt + 0.05, (0.25, 0.55, 0.85)),
         B(bw / 2, -4, bt / 2 - 1, bw / 2 + 3, 4, bt / 2 + 1, (0.2, 0.2, 0.2))]
write_wrl(os.path.join(OUT, 'bateria_603450.wrl'), parts)
print('modelos OK')
