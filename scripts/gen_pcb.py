# -*- coding: utf-8 -*-
"""Genera Euterpe.kicad_pcb: componentes COLOCADOS (sin rutar), nets asignadas,
contorno, ranura FPC, zona de antena, modelos 3D de pantalla y bateria.
KiCad TOP (F.Cu) = cara de componentes (JLCPCB Economic, una cara). BOTTOM = cara de la pantalla."""
import os, sys, math, uuid
try:                      # sin ventanas 'wxWidgets Debug Alert' (asserts internos de KiCad) que paran el script
    import wx; wx.DisableAsserts()
except Exception:
    pass
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts import P, BOARD_W, BOARD_H, DISPLAY, BATTERY, FPC_SLOT

PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
NAME = 'Euterpe'
FPLIB = 'C:/Program Files/KiCad/9.0/share/kicad/footprints/'
OX, OY = 100.0, 100.0
mm = pcbnew.FromMM
UU = lambda k: str(uuid.uuid5(uuid.NAMESPACE_URL, 'reproductor-mp3-bt/' + k))
W, H = BOARD_W, BOARD_H

def MX(x):            # vista frontal (pantalla) -> coordenadas KiCad vistas desde TOP (componentes)
    return W - x

def V(x, y):
    return pcbnew.VECTOR2I(mm(OX + x), mm(OY + y))

def seg(board, a, b, L=pcbnew.Edge_Cuts, w=0.1):
    s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_SEGMENT); s.SetLayer(L)
    s.SetStart(V(*a)); s.SetEnd(V(*b)); s.SetWidth(mm(w)); board.Add(s)

def arc(board, c, r, a0, sweep, L=pcbnew.Edge_Cuts):
    s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_ARC); s.SetLayer(L); s.SetWidth(mm(0.1))
    p = lambda a: V(c[0] + r * math.cos(math.radians(a)), c[1] + r * math.sin(math.radians(a)))
    s.SetArcGeometry(p(a0), p(a0 + sweep / 2), p(a0 + sweep)); board.Add(s)

def outline(board):
    r = 5.0
    seg(board, (r, 0), (W - r, 0)); seg(board, (W, r), (W, H - r)); seg(board, (W - r, H), (r, H)); seg(board, (0, H - r), (0, r))
    arc(board, (W - r, r), r, 270, 90); arc(board, (W - r, H - r), r, 0, 90); arc(board, (r, H - r), r, 90, 90); arc(board, (r, r), r, 180, 90)
    x0, x1 = sorted((MX(FPC_SLOT['x0']), MX(FPC_SLOT['x1'])))
    y0, y1 = FPC_SLOT['y0'], FPC_SLOT['y1']
    rr = (x1 - x0) / 2; cx = (x0 + x1) / 2
    seg(board, (x0, y0 + rr), (x0, y1 - rr)); seg(board, (x1, y0 + rr), (x1, y1 - rr))
    arc(board, (cx, y0 + rr), rr, 180, 180); arc(board, (cx, y1 - rr), rr, 0, 180)

def bbox_mm(fp):
    fab = pcbnew.B_Fab if fp.IsFlipped() else pcbnew.F_Fab
    shapes = [g for g in fp.GraphicalItems() if g.GetLayer() == fab and g.GetClass() == 'PCB_SHAPE']
    if fp.GetReference().startswith('U3') and shapes:     # modulo ESP32: courtyard incluye zona de antena
        bb = shapes[0].GetBoundingBox()
        for g in shapes[1:]: bb.Merge(g.GetBoundingBox())
        return (pcbnew.ToMM(bb.GetLeft()) - OX, pcbnew.ToMM(bb.GetTop()) - OY,
                pcbnew.ToMM(bb.GetRight()) - OX, pcbnew.ToMM(bb.GetBottom()) - OY)
    layer = pcbnew.B_CrtYd if fp.IsFlipped() else pcbnew.F_CrtYd
    try:
        poly = fp.GetCourtyard(layer)
        if poly.OutlineCount() > 0:
            bb = poly.BBox()
            return (pcbnew.ToMM(bb.GetLeft()) - OX, pcbnew.ToMM(bb.GetTop()) - OY,
                    pcbnew.ToMM(bb.GetRight()) - OX, pcbnew.ToMM(bb.GetBottom()) - OY)
    except Exception:
        pass
    xs, ys = [], []
    for pd in fp.Pads():
        b = pd.GetBoundingBox(); xs += [b.GetLeft(), b.GetRight()]; ys += [b.GetTop(), b.GetBottom()]
    return (pcbnew.ToMM(min(xs)) - OX, pcbnew.ToMM(min(ys)) - OY, pcbnew.ToMM(max(xs)) - OX, pcbnew.ToMM(max(ys)) - OY)

def fix_esp_courtyard(fp):
    """el courtyard de la libreria incluye la zona de antena (ya cubierta por la rule-area): lo cambiamos por el cuerpo"""
    x0, y0, x1, y1 = bbox_mm(fp)
    for gi in list(fp.GraphicalItems()):
        if gi.GetLayer() in (pcbnew.F_CrtYd, pcbnew.B_CrtYd):
            fp.Remove(gi)
    s = pcbnew.PCB_SHAPE(fp); s.SetShape(pcbnew.SHAPE_T_RECT); s.SetLayer(pcbnew.F_CrtYd); s.SetWidth(mm(0.05))
    s.SetStart(V(x0 - 0.25, y0 - 0.25)); s.SetEnd(V(x1 + 0.25, y1 + 0.25)); fp.Add(s)

def keypad_ok(n, keypads):
    if keypads == 'num': return n.isdigit()
    if keypads == 'alpha': return n[:1] in 'AB' and n[1:].isdigit()
    if keypads == '1-8': return n.isdigit() and 1 <= int(n) <= 8
    return True

def facing(fp, keypads):
    x0, y0, x1, y1 = bbox_mm(fp); cx, cy = (x0 + x1) / 2, (y0 + y1) / 2
    pts = [(pcbnew.ToMM(pd.GetPosition().x) - OX, pcbnew.ToMM(pd.GetPosition().y) - OY)
           for pd in fp.Pads() if keypad_ok(pd.GetNumber(), keypads)]
    px = sum(p[0] for p in pts) / len(pts); py = sum(p[1] for p in pts) / len(pts)
    dx, dy = cx - px, cy - py
    return ('+x' if dx > 0 else '-x') if abs(dx) > abs(dy) else ('+y' if dy > 0 else '-y')

def place(fp, p):
    x, y = MX(p['pos'][0]), p['pos'][1]
    want = {'-x': '+x', '+x': '-x'}.get(p['dir'], p['dir'])      # espejado
    fp.SetPosition(V(x, y))
    if p['side'] == 'D':
        fp.Flip(V(x, y), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
    for r in ([p['rot']] if not p['dir'] else [0, 90, 180, 270]):
        fp.SetOrientationDegrees(r)
        if not p['dir'] or facing(fp, p['keypads']) == want:
            break
    else:
        raise RuntimeError('sin orientacion valida para ' + p['ref'])
    x0, y0, x1, y1 = bbox_mm(fp)
    fp.Move(pcbnew.VECTOR2I(mm(x - (x0 + x1) / 2), mm(y - (y0 + y1) / 2)))

def add_model(fp, fname, offset=(0, 0, 0), rot=(0, 0, 0), opacity=1.0):
    m = pcbnew.FP_3DMODEL()
    m.m_Filename = '${KIPRJMOD}/3d/' + fname
    m.m_Offset = pcbnew.VECTOR3D(*offset); m.m_Rotation = pcbnew.VECTOR3D(*rot)
    m.m_Scale = pcbnew.VECTOR3D(1, 1, 1); m.m_Opacity = opacity; m.m_Show = True
    fp.Add3DModel(m)

def mech_fp(board, ref, x, y, bottom=False):
    """huella solo-PCB para un modelo 3D; (x,y) ya en coordenadas KiCad"""
    fp = pcbnew.FOOTPRINT(board)
    fp.SetFPID(pcbnew.LIB_ID('Mecanica', ref)); fp.SetReference(ref); fp.SetValue(ref)
    fp.Reference().SetVisible(False); fp.Value().SetVisible(False)
    fp.SetAttributes(pcbnew.FP_BOARD_ONLY | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
    fp.SetPosition(V(x, y)); board.Add(fp)
    if bottom:
        fp.Flip(V(x, y), pcbnew.FLIP_DIRECTION_LEFT_RIGHT)
    return fp

def rect(board, layer, x0, y0, x1, y1, w=0.12):
    s = pcbnew.PCB_SHAPE(board); s.SetShape(pcbnew.SHAPE_T_RECT); s.SetLayer(layer); s.SetWidth(mm(w))
    s.SetStart(V(min(x0, x1), y0)); s.SetEnd(V(max(x0, x1), y1)); board.Add(s)

def text(board, layer, s, x, y, size=1.2, mirror=False):
    t = pcbnew.PCB_TEXT(board); t.SetText(s); t.SetLayer(layer); t.SetPosition(V(x, y))
    t.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size))); t.SetTextThickness(mm(size * 0.15))
    t.SetMirrored(mirror); board.Add(t)

def build(assembly=None):
    board = pcbnew.CreateEmptyBoard()
    board.SetCopperLayerCount(4)
    ds = board.GetDesignSettings()
    # reglas JLCPCB 4 capas (skill jlcpcb): 0.09 mm pista/espacio, via 0.25/0.15 -> dejamos margen
    ds.m_TrackMinWidth = mm(0.1); ds.m_MinClearance = mm(0.1); ds.m_ViasMinSize = mm(0.3)
    ds.m_MinThroughDrill = mm(0.15); ds.m_ViasMinAnnularWidth = mm(0.075); ds.m_CopperEdgeClearance = mm(0.3)
    ds.SetBoardThickness(mm(1.6))
    outline(board)

    nets = {}
    def net(n):
        if n not in nets:
            ni = pcbnew.NETINFO_ITEM(board, n); board.Add(ni); nets[n] = ni
        return nets[n]

    for p in P:
        lib, name = p['fp'].split(':')
        fp = pcbnew.FootprintLoad(FPLIB + lib + '.pretty', name)
        assert fp, p['fp']
        fp.SetReference(p['ref']); fp.SetValue(p['value'])
        fp.SetPath(pcbnew.KIID_PATH('/' + UU(p['ref'])))
        fp.SetFPID(pcbnew.LIB_ID(lib, name))
        board.Add(fp)
        if p['lcsc']:
            try:
                fp.SetField('LCSC', p['lcsc'])
                fp.GetFieldByName('LCSC').SetVisible(False)
            except Exception as e:
                print('aviso campo LCSC', p['ref'], e)
        padnames = {pd.GetNumber() for pd in fp.Pads()}
        for pin in p['nets']:
            assert pin in padnames, (p['ref'], pin, 'no existe en la huella')
        for pd in fp.Pads():
            n = p['nets'].get(pd.GetNumber())
            if n: pd.SetNet(net(n))
        place(fp, p)
        if p['ref'] in ('J6', 'J7') or p['ref'].startswith('H'):
            fp.SetAttributes(fp.GetAttributes() | pcbnew.FP_EXCLUDE_FROM_BOM | pcbnew.FP_EXCLUDE_FROM_POS_FILES)
        fp.Reference().SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); fp.Reference().SetTextThickness(mm(0.15))
        if p['ref'] == 'U3':
            fix_esp_courtyard(fp)

    d = DISPLAY
    disp = mech_fp(board, 'PANTALLA', MX(d['cx']), d['cy'], bottom=True)
    add_model(disp, 'pantalla_2p8.wrl', offset=(0, 0, 0.2))
    x0, x1 = MX(d['cx'] - d['w'] / 2), MX(d['cx'] + d['w'] / 2)
    rect(board, pcbnew.B_Fab, x0, d['cy'] - d['h'] / 2, x1, d['cy'] + d['h'] / 2)
    rect(board, pcbnew.B_SilkS, x0, d['cy'] - d['h'] / 2, x1, d['cy'] + d['h'] / 2, 0.15)
    text(board, pcbnew.B_SilkS, 'PANTALLA 2.8" IPS (cinta doble cara)', MX(d['cx']), d['cy'], 2.0, mirror=True)
    b = BATTERY
    bat = mech_fp(board, 'BATERIA', MX(b['cx']), b['cy'])
    if not os.environ.get('SIN_BATERIA'):
        add_model(bat, 'bateria_603450.wrl', offset=(0, 0, b['gap']))
    rect(board, pcbnew.F_Fab, MX(b['cx'] - b['w'] / 2), b['cy'] - b['h'] / 2, MX(b['cx'] + b['w'] / 2), b['cy'] + b['h'] / 2)
    text(board, pcbnew.F_SilkS, 'Euterpe v1', MX(42), 52.6, 1.0)
    text(board, pcbnew.F_SilkS, 'RST', MX(8), 41.0, 0.8)
    text(board, pcbnew.F_SilkS, 'BOOT', MX(15), 41.0, 0.8)
    # polaridad de la bateria junto a J2 (pin 1 = +, pin 2 = -)
    j2 = board.FindFootprintByReference('J2')
    for pd in j2.Pads():
        if pd.GetNumber() in ('1', '2'):
            px, py = pcbnew.ToMM(pd.GetPosition().x), pcbnew.ToMM(pd.GetPosition().y)
            cx, cy = pcbnew.ToMM(j2.GetPosition().x), pcbnew.ToMM(j2.GetPosition().y)
            dx, dy = px - cx, py - cy
            n = max((dx * dx + dy * dy) ** 0.5, 0.1)
            t = pcbnew.PCB_TEXT(board); t.SetText('+' if pd.GetNumber() == '1' else '-')
            t.SetLayer(pcbnew.F_SilkS); t.SetTextSize(pcbnew.VECTOR2I(mm(1.5), mm(1.5))); t.SetTextThickness(mm(0.25))
            t.SetPosition(pcbnew.VECTOR2I(mm(px + dx / n * 2.6), mm(py + dy / n * 2.6)))
            board.Add(t)

    # zona sin cobre bajo la antena del ESP32 (todas las capas)
    esp = board.FindFootprintByReference('U3')
    ex0, ey0, ex1, ey1 = bbox_mm(esp)
    z = pcbnew.ZONE(board); z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True); z.SetDoNotAllowCopperPour(True)
    z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET(); [ls.AddLayer(l) for l in (pcbnew.F_Cu, pcbnew.In1_Cu, pcbnew.In2_Cu, pcbnew.B_Cu)]
    z.SetLayerSet(ls); z.SetZoneName('ANTENA_ESP32')
    ch = pcbnew.SHAPE_LINE_CHAIN()          # contorno cerrado antes de anadirlo (evita el aviso de wxWidgets)
    for (x, y) in [(ex1 - 7.0, ey0 - 0.5), (W + 0.5, ey0 - 0.5), (W + 0.5, ey1 + 0.5), (ex1 - 7.0, ey1 + 0.5)]:
        ch.Append(mm(OX + x), mm(OY + y))
    ch.SetClosed(True); z.Outline().AddOutline(ch)
    board.Add(z)

    if assembly:
        assembly(board)
    return board

if __name__ == '__main__':
    board = build()
    out = os.path.join(PRJ, NAME + '.kicad_pcb')
    pcbnew.SaveBoard(out, board)
    for fp in board.GetFootprints():
        if fp.GetReference() in ('U1', 'U3', 'J1', 'J2', 'J3', 'J4', 'J5', 'SW1'):
            print(fp.GetReference(), ['%.1f' % v for v in bbox_mm(fp)], fp.GetOrientationDegrees(), 'B' if fp.IsFlipped() else 'F')
    print('OK', out)
