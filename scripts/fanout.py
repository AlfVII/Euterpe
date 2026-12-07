# -*- coding: utf-8 -*-
"""Remate del rutado: une al plano interior (GND en In1, 3V3 en In2) los pads SMD de esas redes que
Freerouting dejo sin conectar, con una pista corta + via, verificando separaciones con todo el cobre.
Lee las conexiones pendientes del informe DRC de kicad-cli.  Uso: python(KiCad) scripts/fanout.py"""
import os, re, math, subprocess
try:                      # sin ventanas 'wxWidgets Debug Alert' (asserts internos de KiCad) que paran el script
    import wx; wx.DisableAsserts()
except Exception:
    pass
import pcbnew

PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
PCB = os.path.join(PRJ, 'Euterpe.kicad_pcb')
CLI = r'C:\Program Files\KiCad\9.0\bin\kicad-cli.exe'
REP = os.path.join(PRJ, 'rutado', 'drc_fanout.txt')
mm = pcbnew.FromMM
PLANE_NETS = ('GND', '3V3')
VIA_D, VIA_DR, TRK_W, CLR = 0.45, 0.25, 0.2, 0.18

def pending_pads():
    subprocess.run([CLI, 'pcb', 'drc', '-o', REP, PCB], capture_output=True)
    t = open(REP, encoding='utf-8', errors='ignore').read()
    out = set()
    for blk in t.split('\n['):
        if not blk.startswith('unconnected_items'):
            continue
        for ref_pad in re.findall(r'Pad (\S+) \[(GND|3V3)\] of (\S+) on', blk):
            out.add((ref_pad[2], ref_pad[0], ref_pad[1]))
    return out

def near(b, c, r=4.0):
    R = pcbnew.FromMM(r)
    box = pcbnew.BOX2I(pcbnew.VECTOR2I(c.x - R, c.y - R), pcbnew.VECTOR2L(2 * R, 2 * R))
    pads = [pd for fp in b.GetFootprints() for pd in fp.Pads() if pd.GetBoundingBox().Intersects(box)]
    trks = [t for t in b.GetTracks() if t.GetBoundingBox().Intersects(box)]
    return pads, trks

def collides(b, shape, layers, net, clr, skip=None, nb=None):
    """True si la forma choca (con margen clr) con cobre de otra red en esas capas o con el borde/keepouts"""
    pads, trks = nb
    for pd in pads:
            if skip is not None and pd.m_Uuid == skip.m_Uuid:
                continue
            for L in layers:
                if not pd.IsOnLayer(L):
                    continue
                same = pd.GetNetname() == net and net != ''
                # mismo net: no debe solaparse con otro pad (salvo el propio) para no puentear pasta
                if pd.GetEffectiveShape(L).Collide(shape, mm(clr if not same else 0.1)):
                    return True
    for t in trks:
        if t.GetNetname() == net:
            continue
        for L in layers:
            if t.IsOnLayer(L) and t.GetEffectiveShape(L).Collide(shape, mm(clr)):
                return True
    zones = list(b.Zones()) + [z for fp in b.GetFootprints() for z in fp.Zones()]   # tambien keepouts de huellas
    is_via = isinstance(shape, pcbnew.SHAPE_CIRCLE)
    for z in zones:
        if z.GetIsRuleArea() and (z.GetDoNotAllowVias() if is_via else z.GetDoNotAllowTracks()):
            for L in layers:
                if z.IsOnLayer(L) and z.Outline().Collide(shape, 0):
                    return True
    return False

def edge_ok(b, pos, r):
    bb = b.GetBoardEdgesBoundingBox()
    m = mm(r + 0.4)
    return bb.GetLeft() + m < pos.x < bb.GetRight() - m and bb.GetTop() + m < pos.y < bb.GetBottom() - m

def place_vias(b, pads):
    """via + pista corta junto a cada pad; devuelve (colocadas, lista de fallos)"""
    done, fail = 0, []
    all_layers = [pcbnew.F_Cu, pcbnew.B_Cu]
    for pd in pads:
        net = pd.GetNetname(); c = pd.GetPosition()
        L = pcbnew.F_Cu if pd.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu
        ok = False; nb = near(b, c)
        for dist in [0.6 + 0.15 * i for i in range(17)]:
            for k in range(36):
                a = 2 * math.pi * k / 36
                v = pcbnew.VECTOR2I(int(c.x + mm(dist) * math.cos(a)), int(c.y + mm(dist) * math.sin(a)))
                if not edge_ok(b, v, VIA_D / 2):
                    continue
                if collides(b, pcbnew.SHAPE_CIRCLE(v, mm(VIA_D / 2)), all_layers, net, CLR, skip=pd, nb=nb):
                    continue
                if collides(b, pcbnew.SHAPE_SEGMENT(c, v, mm(TRK_W)), [L], net, CLR, skip=pd, nb=nb):
                    continue
                t = pcbnew.PCB_TRACK(b); t.SetStart(c); t.SetEnd(v); t.SetWidth(mm(TRK_W)); t.SetLayer(L)
                t.SetNet(pd.GetNet()); b.Add(t)
                via = pcbnew.PCB_VIA(b); via.SetPosition(v); via.SetWidth(mm(VIA_D)); via.SetDrill(mm(VIA_DR))
                via.SetNet(pd.GetNet()); via.SetViaType(pcbnew.VIATYPE_THROUGH); b.Add(via)
                nb[1].extend([t, via]); ok = True; break
            if ok:
                break
        if ok:
            done += 1
        else:
            fail.append('%s.%s' % (pd.GetParentFootprint().GetReference(), pd.GetNumber()))
    return done, fail

def plane_pads(b):
    """pads SMD de GND/3V3 (los de agujero pasante ya tocan los planos)"""
    out = []
    for fp in b.GetFootprints():
        for pd in fp.Pads():
            if (fp.GetReference(), pd.GetNumber()) in (('U5', '3'), ('U5', '7'), ('U5', '9')):
                continue                      # unidos al pad central en preroute_power
            if pd.GetNetname() in PLANE_NETS and pd.GetAttribute() == pcbnew.PAD_ATTRIB_SMD:
                out.append(pd)
    return out

def main():
    b = pcbnew.LoadBoard(PCB)
    todo = pending_pads()
    print('pads pendientes de plano:', len(todo))
    pads = []
    for ref, num, net in sorted(todo):
        pads += [p for p in b.FindFootprintByReference(ref).Pads() if p.GetNumber() == num and p.GetNetname() == net]
    done, fail = place_vias(b, pads)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(PCB, b)
    print('vias anadidas:', done, ' sin sitio:', fail)

if __name__ == '__main__':
    main()
