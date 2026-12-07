# -*- coding: utf-8 -*-
"""Cierra las conexiones que el autorrutador dejo pendientes (informe DRC de kicad-cli):
pista recta o en L en la capa del pad; si no cabe, por B.Cu con una via en cada extremo.
Siempre comprueba separaciones (0.18 mm) con todo el cobre de otras redes.
Uso: python(KiCad) scripts/close_gaps.py"""
import os, re, sys, math, subprocess
try:
    import wx; wx.DisableAsserts()
except Exception:
    pass
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fanout as F

mm = pcbnew.FromMM
W, CLR = 0.25, 0.18

def pending(rep):
    subprocess.run([F.CLI, 'pcb', 'drc', '-o', rep, F.PCB], capture_output=True)
    t = open(rep, encoding='utf-8', errors='ignore').read()
    out = []
    for blk in t.split('\n['):
        if not blk.startswith('unconnected_items') or 'Zone' in blk:
            continue
        pts = re.findall(r'@\(([\d.]+) mm, ([\d.]+) mm\): (\w+).*?\[([^\]]+)\]', blk)
        if len(pts) == 2:
            out.append([(float(x), float(y), kind, net) for x, y, kind, net in pts])
    return out

def detours(A, C):
    """recta, dos L y caminos en U/Z de tres tramos que rodean obstaculos"""
    V = pcbnew.VECTOR2I
    out = [[A, C], [A, V(C.x, A.y), C], [A, V(A.x, C.y), C]]
    for d in [0.3 * i for i in range(1, 11)]:
        for sgn in (1, -1):
            o = mm(d * sgn)
            out.append([A, V(A.x, A.y + o), V(C.x, A.y + o), C])
            out.append([A, V(A.x, C.y + o), V(C.x, C.y + o), C])
            out.append([A, V(A.x + o, A.y), V(A.x + o, C.y), C])
            out.append([A, V(C.x + o, A.y), V(C.x + o, C.y), C])
    return out

def free(b, shape, layer, net, nb):
    return not F.collides(b, shape, [layer], net, CLR, nb=nb)

def try_path(b, pts, layer, net, nb, w=W):
    for a, c in zip(pts, pts[1:]):
        if not free(b, pcbnew.SHAPE_SEGMENT(a, c, mm(w)), layer, net, nb):
            return False
    return True

def add_path(b, pts, layer, netobj, w=W):
    for a, c in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b); t.SetStart(a); t.SetEnd(c); t.SetWidth(mm(w)); t.SetLayer(layer)
        t.SetNet(netobj); b.Add(t)

def main():
    b = pcbnew.LoadBoard(F.PCB)
    rep = os.path.join(F.PRJ, 'rutado', 'drc_gaps.txt')
    todo = pending(rep)
    print('pendientes:', len(todo))
    nets = b.GetNetsByName(); fixed, left = 0, []
    for (x1, y1, k1, net), (x2, y2, k2, _) in todo:
        A = pcbnew.VECTOR2I(mm(x1), mm(y1)); C = pcbnew.VECTOR2I(mm(x2), mm(y2))
        mid = pcbnew.VECTOR2I((A.x + C.x) // 2, (A.y + C.y) // 2)
        nb = F.near(b, mid, r=max(abs(x1 - x2), abs(y1 - y2)) / 2 + 4)
        nb = ([p for p in nb[0] if p.GetNetname() != net], nb[1])   # los pads de la misma red son destino, no obstaculo
        no = nets[net]; done = False
        for pts in detours(A, C):                                         # 1) en F.Cu
            if try_path(b, pts, pcbnew.F_Cu, net, nb):
                add_path(b, pts, pcbnew.F_Cu, no); done = True; break
        if not done:                                              # 2) por B.Cu: via junto a cada extremo
            vs = []
            for P in (A, C):
                best = None
                for d in [0.6 + 0.15 * i for i in range(14)]:
                    for j in range(24):
                        a = 2 * math.pi * j / 24
                        V = pcbnew.VECTOR2I(int(P.x + mm(d) * math.cos(a)), int(P.y + mm(d) * math.sin(a)))
                        if (not F.collides(b, pcbnew.SHAPE_CIRCLE(V, mm(F.VIA_D / 2)), [pcbnew.F_Cu, pcbnew.B_Cu], net, CLR, nb=nb)
                                and try_path(b, [P, V], pcbnew.F_Cu, net, nb)):
                            best = V; break
                    if best: break
                vs.append(best)
            if all(vs):
                Va, Vc = vs
                for pts in detours(Va, Vc):
                    if try_path(b, pts, pcbnew.B_Cu, net, nb):
                        add_path(b, [A, Va], pcbnew.F_Cu, no); add_path(b, [Vc, C], pcbnew.F_Cu, no)
                        add_path(b, pts, pcbnew.B_Cu, no)
                        for V in (Va, Vc):
                            v = pcbnew.PCB_VIA(b); v.SetPosition(V); v.SetWidth(mm(F.VIA_D)); v.SetDrill(mm(F.VIA_DR))
                            v.SetNet(no); b.Add(v)
                        done = True; break
        if done:
            fixed += 1
        else:
            left.append('%s @(%.2f,%.2f)-(%.2f,%.2f)' % (net, x1, y1, x2, y2))
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(F.PCB, b)
    print('cerradas:', fixed, ' sin cerrar:', left)

if __name__ == '__main__':
    main()
