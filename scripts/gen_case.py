# -*- coding: utf-8 -*-
"""Carcasa imprimible en 3D (90 x 60 mm, ~19 mm de grosor) para el Reproductor MP3 BT.
Piezas: tapa frontal (lila), tapa trasera (rosa), boton de encendido y botones de volumen +/-.
Coordenadas de diseno: vista frontal, x,y en mm como la PCB (0..84, 0..54), z=0 en la cara de la pantalla de la PCB,
+z hacia la pantalla. Salida: STL (orientados para imprimir) + WRL para el render de KiCad."""
import os, sys, math
import numpy as np
from manifold3d import Manifold, CrossSection, JoinType
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts import P, BOARD_W, BOARD_H, DISPLAY, BATTERY
from wrl import write_wrl, write_stl

THEME = os.environ.get('CARCASA', 'armadura')   # 'armadura' (inspirada en un villano con mascara de metal y capucha verde) o 'kawaii'
PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
STL = os.path.join(PRJ, 'carcasa_stl'); WRL = os.path.join(PRJ, '3d')
os.makedirs(STL, exist_ok=True)
pos = {p['ref']: p['pos'] for p in P}

# ---------------- medidas
CW, CH = 90.0, 60.0                 # exterior
CX, CY = BOARD_W / 2, BOARD_H / 2   # centro
WALL = 2.0
R_OUT = 9.0
Z_FRONT_IN, Z_FRONT_OUT = 4.4, 6.0  # pared frontal (pantalla hasta 4.2)
Z_SPLIT = -1.6                      # union de las dos tapas = cara de componentes de la PCB
Z_BACK_IN, Z_BACK_OUT = -11.4, -13.0

def rrect(w, h, r, cx=CX, cy=CY):
    r = min(r, w / 2 - 0.01, h / 2 - 0.01)
    return CrossSection.square((w - 2 * r, h - 2 * r), True).offset(r, JoinType.Round, circular_segments=48).translate((cx, cy))

def prism(cs, z0, z1):
    return cs.extrude(z1 - z0).translate((0, 0, z0))

def cyl(x, y, r, z0, z1):
    return Manifold.cylinder(z1 - z0, r, r, 48).translate((x, y, z0))

def box(x0, y0, z0, x1, y1, z1):
    return Manifold.cube((x1 - x0, y1 - y0, z1 - z0)).translate((x0, y0, z0))

def heart(cx, cy, s):
    pts = []
    for k in range(80):
        t = 2 * math.pi * k / 80
        x = 16 * math.sin(t) ** 3
        y = 13 * math.cos(t) - 5 * math.cos(2 * t) - 2 * math.cos(3 * t) - math.cos(4 * t)
        pts.append((cx + x * s / 32, cy - y * s / 32))     # y hacia abajo en coords de PCB
    cs = CrossSection([pts])
    return cs if cs.area() > 0 else CrossSection([pts[::-1]])

def star(cx, cy, r, ri=None, n=5, rot=-90):
    return _star(cx, cy, r, ri, n, rot)

def _star(cx, cy, r, ri=None, n=5, rot=-90):
    ri = ri or r * 0.45
    pts = [(cx + (r if i % 2 == 0 else ri) * math.cos(math.radians(rot + 180 * i / n)),
            cy + (r if i % 2 == 0 else ri) * math.sin(math.radians(rot + 180 * i / n))) for i in range(2 * n)]
    cs = CrossSection([pts])
    return cs if cs.area() > 0 else CrossSection([pts[::-1]])

def moon(cx, cy, r):
    return CrossSection.circle(r, 48).translate((cx, cy)) - CrossSection.circle(r * 0.85, 48).translate((cx + r * 0.45, cy - r * 0.2))

def note(cx, cy, s):
    head = CrossSection.circle(0.32 * s, 32).scale((1.25, 0.9)).translate((cx, cy))
    stem = CrossSection.square((0.12 * s, 1.1 * s)).translate((cx + 0.28 * s, cy - 1.1 * s))
    flag = CrossSection([[(cx + 0.4 * s, cy - 1.1 * s), (cx + 0.85 * s, cy - 0.75 * s), (cx + 0.75 * s, cy - 0.6 * s), (cx + 0.4 * s, cy - 0.85 * s)]])
    return head + stem + flag

# ---------------- posiciones de los elementos (vista frontal)
d = DISPLAY
WIN = rrect(d['aa_w'] + 0.8, d['aa_h'] + 0.8, 2.0, d['cx'] + d.get('aa_dx', 0), d['cy'])
HOLES = [pos['H1'], pos['H2']]
USB = pos['J1'][0]
BTN_X = pos['SW1'][0]
VOL = [pos['SW4'][0], pos['SW5'][0]]      # x de vol+ (estrella) y vol- (luna), canto superior
LED = pos['D3']
PINS = [pos['SW2'], pos['SW3']]
Z_ACT = Z_SPLIT - 0.7          # centro de los actuadores laterales EVQP7C
Z_USB = Z_SPLIT - 1.6          # centro del USB-C

outer = rrect(CW, CH, R_OUT)
inner = rrect(CW - 2 * WALL, CH - 2 * WALL, R_OUT - WALL)

# ---------------- tema armadura: utilidades
def hullp(pts):
    return CrossSection.hull_points([tuple(p) for p in pts])

def groove_line(pts, w=0.6):
    """polilinea -> franja de ancho w (union de envolventes de segmentos)"""
    cs = None
    for (x0, y0), (x1, y1) in zip(pts[:-1], pts[1:]):
        seg = CrossSection.circle(w / 2, 12).translate((x0, y0)) + CrossSection.circle(w / 2, 12).translate((x1, y1))
        seg = seg.hull()
        cs = seg if cs is None else cs + seg
    return cs

def rivet_ring(x, y, r=1.2):
    return CrossSection.circle(r, 32).translate((x, y)) - CrossSection.circle(r - 0.45, 32).translate((x, y))

MASK_C = (42.0, 27.5)
def mask_outline(cx, cy, grow=0.0):
    pts = [(-12, -17), (12, -17), (13, -6), (12, 6), (7, 17), (-7, 17), (-12, 6), (-13, -6)]
    cs = hullp([(cx + x, cy + y) for x, y in pts])
    return cs.offset(-1.5, JoinType.Round).offset(1.5 + grow, JoinType.Round)

def mask_piece():
    """mascara metalica (pieza aparte, se pega en la trasera). z=0 cara pegada, +z cara vista"""
    T = 1.6
    m = prism(mask_outline(0, 0), 0, T)
    m -= prism(mask_outline(0, 0, -0.9) ^ CrossSection.square((40, 6), True).translate((0, -10.5)), T - 0.3, T + 1)  # banda de la frente rebajada
    for sx in (-1, 1):                                                            # ojos rasgados
        m -= prism(hullp([(sx * 2.4, -4.2), (sx * 9.6, -5.6), (sx * 9.6, -3.2), (sx * 2.4, -2.4)]), T - 1.1, T + 1)
        m -= prism(groove_line([(sx * 10.0, -1.5), (sx * 9.0, 8.0), (sx * 6.5, 15.5)], 0.5), T - 0.4, T + 1)  # juntas mejillas
    for x in (-9, -4.5, 0, 4.5, 9):                                              # remaches de la frente
        m += cyl(x, -10.5, 0.75, T - 0.35, T + 0.35)
    m += prism(hullp([(-1.0, -3.5), (1.0, -3.5), (1.7, 6.0), (-1.7, 6.0)]), T - 0.01, T + 0.5)  # nariz
    m -= prism(rrect(13.5, 3.2, 1.0, 0, 10.6), T - 1.0, T + 1)                   # boca
    for x in (-4.5, -2.25, 0, 2.25, 4.5):
        m += box(x - 0.4, 9.0, T - 1.05, x + 0.4, 12.2, T)                        # rejilla de la boca
    for x, y in ((-10.5, 4.0), (10.5, 4.0), (-6.0, 14.0), (6.0, 14.0)):
        m += cyl(x, y, 0.7, T - 0.01, T + 0.3)
    return m

def side_cuts():
    """agujeros comunes a ambas tapas (atraviesan la pared en la zona de union)"""
    c = []
    # USB-C (pared inferior)
    c.append(prism(rrect(9.8, 3.9, 1.9, USB, 0), 0, 6).rotate((90, 0, 0)).translate((0, CH / 2 + CY + 2, Z_USB)))
    c.append(prism(rrect(12.8, 7.0, 3.4, USB, 0), 0, 2).rotate((90, 0, 0)).translate((0, CH / 2 + CY + 1.2, Z_USB)))
    # tecla corazon (pared superior): agujero del vastago
    for bx in [BTN_X] + VOL:
        c.append(box(bx - 2.2, -3.5, Z_ACT - 1.6, bx + 2.2, 0.5, Z_ACT + 1.6))
    return c

def pocket_cuts():
    """rebajes exteriores donde asientan las teclas"""
    c = []
    return c

# ---------------- tapa frontal (lila)
front = prism(outer, Z_SPLIT, Z_FRONT_OUT) - prism(inner, Z_SPLIT - 1, Z_FRONT_IN)
front -= prism(WIN, Z_FRONT_IN - 1, Z_FRONT_OUT + 1)
front -= prism(WIN.offset(1.2, JoinType.Round), Z_FRONT_OUT - 0.6, Z_FRONT_OUT + 1)     # chaflan/escalon de la ventana
for hx, hy in HOLES:                                                                       # torretas de tornillo M2
    front += cyl(hx, hy, 2.6, 0.0, Z_FRONT_IN + 0.1)
    front -= cyl(hx, hy, 0.85, -0.5, Z_FRONT_IN - 0.6)
if THEME == 'kawaii':
    # decoracion en relieve (franja derecha): corazon, estrella, notas
    dec = heart(80.6, 17.0, 7.0) + star(80.6, 36.5, 3.6) + note(79.8, 28.0, 4.2)
    front += prism(dec, Z_FRONT_OUT - 0.01, Z_FRONT_OUT + 0.6)
else:
    # placa de armadura: junta grabada alrededor del visor, remaches, rejilla vertical a la derecha
    wx = d['cx'] + d.get('aa_dx', 0)
    bez = WIN.offset(3.4, JoinType.Round)
    eng = bez.offset(0.6, JoinType.Round) - bez
    hx, hy = (d['aa_w'] + 0.8) / 2 + 2.0, (d['aa_h'] + 0.8) / 2 + 2.0
    for x in (wx - hx, wx - hx / 3, wx + hx / 3, wx + hx):
        for y in (d['cy'] - hy, d['cy'] + hy):
            eng += rivet_ring(x, y, 1.0)
    for x in (wx - hx, wx + hx):
        eng += rivet_ring(x, d['cy'], 1.0)
    gx = 79.5
    for k in range(4):                                                     # rejilla
        eng += rrect(1.3, 22.0, 0.65, gx - 3.6 + 2.4 * k, d['cy'])
    eng += groove_line([(wx + hx + 4.0, 11.0), (86.0, 11.0)]) + groove_line([(wx + hx + 4.0, 43.0), (86.0, 43.0)])
    for y in (6.5, 47.5):
        eng += rivet_ring(gx, y, 1.2)
    front -= prism(eng, Z_FRONT_OUT - 0.5, Z_FRONT_OUT + 1)
for c in side_cuts():
    front -= c

# ---------------- tapa trasera (rosa)
back = prism(outer, Z_BACK_OUT, Z_SPLIT) - prism(inner, Z_BACK_IN, Z_SPLIT + 1)
lip = prism(rrect(CW - 2 * WALL - 0.3, CH - 2 * WALL - 0.3, R_OUT - WALL), Z_SPLIT - 0.01, -0.3) - \
      prism(rrect(BOARD_W + 0.4, BOARD_H + 0.4, 5.2), Z_SPLIT - 1, 0)
lip -= box(USB - 7, BOARD_H - 2, Z_SPLIT - 1, USB + 7, CH, 1)              # hueco USB
lip -= box(BTN_X - 5, -5, Z_SPLIT - 1, BTN_X + 5, 2, 1)                    # hueco tecla
for vx in VOL:
    lip -= box(vx - 5, -5, Z_SPLIT - 1, vx + 5, 2, 1)                     # hueco volumen
back += lip
for hx, hy in HOLES:                                                       # postes con tornillo desde atras
    back += cyl(hx, hy, 2.6, Z_BACK_IN - 0.1, Z_SPLIT)
    back -= cyl(hx, hy, 1.2, Z_BACK_OUT - 1, Z_SPLIT + 1)
    back -= cyl(hx, hy, 2.1, Z_BACK_OUT - 1, Z_BACK_OUT + 1.8)            # avellanado cabeza M2
back += cyl(3.2, 31.0, 1.8, Z_BACK_IN - 0.1, Z_SPLIT)                      # apoyo PCB lado izquierdo
back += cyl(42.0, 52.2, 1.4, Z_BACK_IN - 0.1, Z_SPLIT)                     # apoyo PCB abajo
# marco que sujeta la bateria
b = BATTERY
frame = prism(rrect(b['w'] + 3.0, b['h'] + 3.0, 1.5, b['cx'], b['cy']), Z_BACK_IN - 0.1, Z_BACK_IN + 4.0) - \
        prism(rrect(b['w'] + 0.8, b['h'] + 0.8, 0.8, b['cx'], b['cy']), Z_BACK_IN - 1, Z_BACK_IN + 5)
frame -= box(b['cx'] + b['w'] / 2 - 2, b['cy'] - 6, Z_BACK_IN - 1, b['cx'] + b['w'] / 2 + 3, b['cy'] + 6, 0)   # salida cables
back += frame
# ventana corazon del LED de carga + guia de luz
back += cyl(LED[0], LED[1], 2.6, Z_BACK_IN - 0.1, Z_SPLIT - 1.2)
back -= cyl(LED[0], LED[1], 1.7, Z_BACK_OUT - 1, Z_SPLIT)
if THEME == 'kawaii':
    back -= prism(heart(LED[0], LED[1], 6.0), Z_BACK_OUT - 1, Z_BACK_OUT + 0.6)
else:
    back -= prism(CrossSection.circle(2.4, 32).translate(LED) + rivet_ring(LED[0], LED[1], 3.6), Z_BACK_OUT - 1, Z_BACK_OUT + 0.6)
# agujeritos RESET / BOOT con guia para el clip
for (px, py) in PINS:
    back += cyl(px, py, 1.9, Z_BACK_IN - 0.1, Z_SPLIT - 2.9)
    back -= cyl(px, py, 0.8, Z_BACK_OUT - 1, Z_SPLIT)
    back -= cyl(px, py, 1.6, Z_BACK_OUT - 1, Z_BACK_OUT + 0.4)
# decoracion grabada en la trasera (se ve desde atras: espejar x para que quede bien leida)
deco = (star(20, 12, 4.0) + star(70, 44, 3.0) + star(30, 47, 2.2) + heart(62, 14, 7.0) + heart(14, 30, 5.0) +
        note(0, 0, 7.0).mirror((1, 0)).translate((44, 30)) + note(0, 0, 4.5).mirror((1, 0)).translate((54, 24)) + star(78, 22, 2.5) + heart(76, 34, 4.0))
if THEME == 'kawaii':
    back -= prism(deco, Z_BACK_OUT - 1, Z_BACK_OUT + 0.6)
else:
    mx, my = MASK_C
    back -= prism(mask_outline(mx, my, 0.2), Z_BACK_OUT - 1, Z_BACK_OUT + 0.4)            # asiento de la mascara
    hood = (mask_outline(mx, my, 3.6) - mask_outline(mx, my, 2.8)) ^ CrossSection.square((60, 36)).translate((mx - 30, my - 30))
    folds = None
    for k, x0 in enumerate((6.0, 12.5, 19.0)):                             # pliegues de la capucha / capa
        ln = groove_line([(x0 + 1.6 * math.sin(t / 6 * math.pi), 7.0 + t * (30.0 - 3 * k) / 6) for t in range(7)])
        ln2 = groove_line([(84.0 - x0 - 1.6 * math.sin(t / 6 * math.pi), 11.0 + t * (30.0 - 3 * k) / 6) for t in range(7)])
        folds = ln + ln2 if folds is None else folds + ln + ln2
    back -= prism(hood + folds, Z_BACK_OUT - 1, Z_BACK_OUT + 0.5)
for c in side_cuts():
    back -= c

# ---------------- teclas (piezas sueltas)
def side_key(shape_cs, stem_axis, at):
    """tecla: cara decorativa + vastago + pestana interior. stem_axis: '+y' (pared sup) o '+x' (pared izq)"""
    face = prism(shape_cs, 0, 1.8)
    stem = box(-2.0, -1.4, 1.8, 2.0, 1.4, 1.8 + WALL + 0.6)
    flange = box(-3.6, -2.0, 1.8 + WALL - 0.05, 3.6, 2.0, 1.8 + WALL + 0.6)
    k = face + stem + flange
    return k

# botones normales: pastilla redondeada; encendido mas largo, volumen con + / - en relieve (se encuentran al tacto)
def sign(plus):
    cs = CrossSection.square((3.0, 0.7), True)
    if plus:
        cs = cs + CrossSection.square((0.7, 3.0), True)
    return prism(cs, -0.5, 0.01)

power_key = side_key(rrect(8.6, 4.4, 2.2, 0, 0), '+y', None)
volup_key = side_key(rrect(7.0, 4.4, 2.2, 0, 0), '+y', None) + sign(True)
voldn_key = side_key(rrect(7.0, 4.4, 2.2, 0, 0), '+y', None) + sign(False)

def place_top(k, x):     # tecla en la pared superior: la cara queda fuera (y<-3) y el vastago entra hacia +y
    return k.rotate((-90, 0, 0)).translate((x, CY - CH / 2 - 1.8 + 0.4, Z_ACT))

def place_left(k, vy):   # pared izquierda: vastago hacia +x
    return k.rotate((0, 90, 0)).rotate((0, 0, 0)).translate((-CW / 2 + CX - 1.2, vy, Z_ACT))

keys_placed = [place_top(power_key, BTN_X), place_top(volup_key, VOL[0]), place_top(voldn_key, VOL[1])]

# ---------------- exportar
LILA, ROSA, FUCSIA, AMARILLO, MENTA = (0.78, 0.64, 0.95), (1.0, 0.72, 0.84), (1.0, 0.42, 0.66), (1.0, 0.86, 0.35), (0.55, 0.88, 0.80)
if THEME == 'kawaii':
    C_FRONT, C_BACK, C_KEYS = LILA, ROSA, [FUCSIA, AMARILLO, MENTA]
    N_FRONT, N_BACK = '1_tapa_frontal_LILA.stl', '2_tapa_trasera_ROSA.stl'
    MASK = None
else:
    METAL, VERDE, PLATA, OSCURO = (0.50, 0.52, 0.55), (0.16, 0.40, 0.20), (0.74, 0.76, 0.80), (0.28, 0.30, 0.33)
    C_FRONT, C_BACK, C_KEYS = METAL, VERDE, [OSCURO, OSCURO, OSCURO]
    N_FRONT, N_BACK = '1_tapa_frontal_GRIS_METAL.stl', '2_tapa_trasera_VERDE.stl'
    MASK = mask_piece()
for f_ in os.listdir(STL):
    if f_[:2] in ('1_', '2_', '6_'):
        os.remove(os.path.join(STL, f_))

def mesh(m):
    t = m.to_mesh(); return np.asarray(t.vert_properties)[:, :3], np.asarray(t.tri_verts)

def to_model(v, explode=0.0):
    """coords de diseno -> modelo 3D de KiCad (huella en TOP, centro de la placa; KiCad x espejada; z hacia componentes)"""
    v = np.asarray(v, float).copy()
    out = np.empty_like(v)
    out[:, 0] = CX - v[:, 0]
    out[:, 1] = v[:, 1] - CY
    out[:, 2] = -(v[:, 2] - Z_SPLIT) + explode
    out[:, 1] *= -1
    return out

def flipped(f):
    return f[:, ::-1]

for name, m in [('front', front), ('back', back)]:
    print(name, 'volumen %.1f cm3' % (m.volume() / 1000), 'tris', m.num_tri(), 'vacio' if m.is_empty() else 'ok')

# STL para imprimir
def stl(name, m, rot=(0, 0, 0)):
    mm = m.rotate(rot)
    lo = np.asarray(mm.bounding_box()[:3])
    mm = mm.translate((-lo[0], -lo[1], -lo[2]))
    v, f = mesh(mm); write_stl(os.path.join(STL, name), v, f)

stl(N_FRONT, front, (180, 0, 0))     # cara frontal sobre la cama
stl(N_BACK, back)                      # cara trasera sobre la cama
if MASK is not None:
    stl('6_mascara_GRIS_PLATA_pegar_detras.stl', MASK)   # cara pegada sobre la cama
stl('3_boton_encendido.stl', power_key)
stl('4_boton_vol_mas.stl', volup_key)
stl('5_boton_vol_menos.stl', voldn_key)

# WRL para KiCad: cerrado y explotado
for suffix, ex_f, ex_b in [('', 0.0, 0.0), ('_explotada', -28.0, 26.0)]:
    v, f = mesh(front); vf = to_model(v, ex_f)
    v2, f2 = mesh(back); vb = to_model(v2, ex_b)
    parts = [(vf, flipped(f), C_FRONT, 0.0, 0.4), (vb, flipped(f2), C_BACK, 0.0, 0.4)]
    back_parts = [parts[1]]
    if MASK is not None:
        mk = MASK.mirror((0, 0, 1)).translate((MASK_C[0], MASK_C[1], Z_BACK_OUT + 0.4))
        vm, fm = mesh(mk); mp = (to_model(vm, ex_b + (10.0 if suffix else 0.0)), flipped(fm), PLATA, 0.0, 0.7)
        parts.append(mp); back_parts.append(mp)
    for k, col in zip(keys_placed, C_KEYS):
        vk, fk = mesh(k); parts.append((to_model(vk, 0.0 if not suffix else -6.0), flipped(fk), col, 0.0, 0.5))
    write_wrl(os.path.join(WRL, 'carcasa%s.wrl' % suffix), parts)
    write_wrl(os.path.join(WRL, 'carcasa_trasera%s.wrl' % suffix), back_parts)
print('carcasa OK')
