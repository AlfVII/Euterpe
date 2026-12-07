# -*- coding: utf-8 -*-
"""Rutado automatico de Euterpe.kicad_pcb con Freerouting (4 capas: F.Cu senal, In1 GND, In2 3V3, B.Cu senal).
Pasos: clases de red + reglas JLCPCB -> planos GND/3V3 -> DSN -> Freerouting -> SES -> rellenos GND -> guardar.
Uso:  "C:\\Program Files\\KiCad\\9.0\\bin\\python.exe" scripts/route.py  [pasadas]"""
import os, sys, subprocess, shutil
try:                      # sin ventanas 'wxWidgets Debug Alert' (asserts internos de KiCad) que paran el script
    import wx; wx.DisableAsserts()
except Exception:
    pass
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
PCB = os.path.join(PRJ, 'Euterpe.kicad_pcb')
WORK = os.path.join(PRJ, 'rutado')
JAVA = r'C:\Users\alfon\OpenMagnetics\Lab\tools\jdk-17.0.20.1+1-jre\bin\java.exe'
FR = r'C:\Users\alfon\OpenMagnetics\Lab\tools\freerouting-1.9.0.jar'
PASSES = int(os.environ.get('PASADAS', '30'))
mm = pcbnew.FromMM

POWER = ['VBUS', 'VSYS', 'VBAT', 'LED_A', 'LED_K', 'SW1', 'SW2', 'VBUS_IN', 'BAT', 'VOUT', 'PWR_EN']
GNDNETS = ['GND']
USB = ['USB_DP', 'USB_DN', 'USB_C_DP', 'USB_C_DN']

def setup_rules(b):
    ds = b.GetDesignSettings()
    ds.m_CopperEdgeClearance = mm(0.3)
    ds.m_MinClearance = mm(0.15)
    ds.m_TrackMinWidth = mm(0.15)
    ds.m_ViasMinSize = mm(0.45)
    ds.m_MinThroughDrill = mm(0.2)     # JLCPCB 4 capas admite 0.15; las vias termicas del ESP32 son 0.2
    ns = ds.m_NetSettings
    dflt = ns.GetDefaultNetclass()
    dflt.SetClearance(mm(0.18)); dflt.SetTrackWidth(mm(0.2)); dflt.SetViaDiameter(mm(0.55)); dflt.SetViaDrill(mm(0.3))
    def mk(name, w, clr, vd=0.6, vdr=0.3):
        nc = pcbnew.NETCLASS(name)
        nc.SetClearance(mm(clr)); nc.SetTrackWidth(mm(w)); nc.SetViaDiameter(mm(vd)); nc.SetViaDrill(mm(vdr))
        ns.SetNetclass(name, nc)
        return nc
    mk('Potencia', 0.35, 0.18, 0.7, 0.35)
    mk('Tierra', 0.3, 0.18, 0.6, 0.3)
    mk('USB', 0.3, 0.18)
    names = {n for n in b.GetNetsByName().keys()}
    names = {str(n) for n in names}
    for n in names:
        if n in POWER or n == '3V3':
            ns.SetNetclassPatternAssignment(n, 'Potencia')
        elif n in GNDNETS:
            ns.SetNetclassPatternAssignment(n, 'Tierra')
        elif n in USB:
            ns.SetNetclassPatternAssignment(n, 'USB')
    b.SynchronizeNetsAndNetClasses(True)

def outline_pts(b):
    bb = b.GetBoardEdgesBoundingBox()
    return bb.GetLeft(), bb.GetTop(), bb.GetRight(), bb.GetBottom()

def add_zone(b, netname, layer, prio=0, name='', full=False):
    x0, y0, x1, y1 = outline_pts(b)
    z = pcbnew.ZONE(b)
    z.SetLayer(layer)
    z.SetNet(b.FindNet(netname))
    z.SetAssignedPriority(prio)
    z.SetLocalClearance(mm(0.25))
    z.SetMinThickness(mm(0.2))
    z.SetPadConnection(pcbnew.ZONE_CONNECTION_FULL if full else pcbnew.ZONE_CONNECTION_THERMAL)
    z.SetThermalReliefGap(mm(0.25)); z.SetThermalReliefSpokeWidth(mm(0.35))
    z.SetIslandRemovalMode(pcbnew.ISLAND_REMOVAL_MODE_ALWAYS)
    if name: z.SetZoneName(name)
    ch = pcbnew.SHAPE_LINE_CHAIN()
    for (x, y) in [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]:
        ch.Append(int(x), int(y))
    ch.SetClosed(True); z.Outline().AddOutline(ch)
    b.Add(z)
    return z

def keepout(b, x0, y0, x1, y1, name):
    z = pcbnew.ZONE(b); z.SetIsRuleArea(True)
    z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True); z.SetDoNotAllowCopperPour(False)
    z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False)
    ls = pcbnew.LSET(); [ls.AddLayer(l) for l in (pcbnew.F_Cu, pcbnew.B_Cu)]
    z.SetLayerSet(ls); z.SetZoneName(name)
    ch = pcbnew.SHAPE_LINE_CHAIN()
    for (x, y) in [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]:
        ch.Append(int(x), int(y))
    ch.SetClosed(True); z.Outline().AddOutline(ch)
    b.Add(z)

def add_edge_keepouts(b, w=0.45):
    """franjas sin pistas/vias junto al borde y alrededor de la ranura del flex (Freerouting no conoce
    el margen al borde de JLCPCB)"""
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from parts import FPC_SLOT, BOARD_W
    x0, y0, x1, y1 = outline_pts(b); W = mm(w); R = mm(5.5)
    keepout(b, x0, y0, x1, y0 + W, 'KO_SUP'); keepout(b, x0, y1 - W, x1, y1, 'KO_INF')
    keepout(b, x0, y0, x0 + W, y1, 'KO_IZQ'); keepout(b, x1 - W, y0, x1, y1, 'KO_DER')
    for (cx, cy) in [(x0, y0), (x1, y0), (x0, y1), (x1, y1)]:              # esquinas redondeadas R5
        keepout(b, min(cx, cx + (R if cx == x0 else -R)), min(cy, cy + (R if cy == y0 else -R)),
                max(cx, cx + (R if cx == x0 else -R)), max(cy, cy + (R if cy == y0 else -R)), 'KO_ESQ')
    # ranura (coordenadas de vista frontal -> KiCad: x espejada)
    sx0, sx1 = sorted((BOARD_W - FPC_SLOT['x0'], BOARD_W - FPC_SLOT['x1']))
    keepout(b, x0 + mm(sx0 - w), y0 + mm(FPC_SLOT['y0'] - w), x0 + mm(sx1 + w), y0 + mm(FPC_SLOT['y1'] + w), 'KO_RANURA')

def preroute_power(b):
    """lazo critico del TPS63031 (U5) trazado a mano y bloqueado (coordenadas de vista frontal)"""
    bb = b.GetBoardEdgesBoundingBox(); ox, oy = bb.GetLeft(), bb.GetTop()
    k = lambda fx, fy: pcbnew.VECTOR2I(ox + mm(84 - fx), oy + mm(fy))
    nets = b.GetNetsByName()
    paths = [  # (red, ancho, puntos)  pin de U5 -> bobina / condensador
        ('SW2', 0.3, [(37.16, 44.95), (38.9, 44.95)]),
        ('SW1', 0.3, [(37.16, 45.95), (37.9, 45.95), (38.6, 46.45), (39.2, 46.45)]),
        ('3V3', 0.3, [(37.16, 44.45), (37.6, 44.01), (37.6, 42.55)]),
        ('VSYS', 0.3, [(37.16, 46.45), (37.6, 46.89), (37.6, 48.55)]),
        ('GND', 0.25, [(37.16, 45.45), (36.3, 45.45)]),          # PGND (pin 3) al pad central
        ('GND', 0.2, [(34.74, 45.95), (35.6, 45.95)]),           # GND (pin 7) al pad central
        ('GND', 0.2, [(34.74, 44.95), (35.6, 44.95)]),           # GND (pin 9) al pad central
        ('VSYS', 0.25, [(34.74, 45.45), (34.0, 45.45), (33.25, 45.98)]),   # VINA (pin 8) -> C40
    ]
    for net, w, pts in paths:
        for a, c in zip(pts, pts[1:]):
            t = pcbnew.PCB_TRACK(b); t.SetStart(k(*a)); t.SetEnd(k(*c)); t.SetWidth(mm(w))
            t.SetLayer(pcbnew.F_Cu); t.SetNet(nets[net]); t.SetLocked(True); b.Add(t)

def remove_routing(b):
    # zonas primero: tras b.Remove(pista) SWIG pierde los tipos de los objetos siguientes
    zs = [b.GetArea(i) for i in range(b.GetAreaCount())]
    for z in zs:
        if not z.GetIsRuleArea() or z.GetZoneName().startswith('KO_'):
            b.Remove(z)
    for t in list(b.GetTracks()):
        b.Remove(t)

def prepare():
    """carga la placa colocada, reglas + planos, exporta DSN (capas internas como planos de alimentacion)"""
    os.makedirs(WORK, exist_ok=True)
    # placa limpia (solo colocacion) regenerada desde parts.py: borrar pistas con la API rompe SWIG
    subprocess.run([sys.executable, os.path.join(os.path.dirname(os.path.abspath(__file__)), 'gen_pcb.py')], check=True,
                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    b = pcbnew.LoadBoard(PCB)
    assert len(b.GetTracks()) == 0
    remove_routing(b)
    setup_rules(b)
    add_zone(b, 'GND', pcbnew.In1_Cu, 0, 'PLANO_GND')
    add_zone(b, '3V3', pcbnew.In2_Cu, 0, 'PLANO_3V3')
    add_edge_keepouts(b)
    preroute_power(b)
    # vias a los planos ANTES de rutar: Freerouting no las pone y despues no hay sitio
    import fanout
    done, fail = fanout.place_vias(b, fanout.plane_pads(b))
    print('vias a plano:', done, 'sin sitio:', fail)
    dsn = os.path.join(WORK, 'Euterpe.dsn')
    pcbnew.ExportSpecctraDSN(b, dsn)
    t = open(dsn).read()
    for L in ('In1.Cu', 'In2.Cu'):
        t = t.replace('(layer %s\n      (type signal)' % L, '(layer %s\n      (type power)' % L)
    open(dsn, 'w').write(t)
    pcbnew.SaveBoard(PCB, b)
    return dsn

def run_freerouting(dsn, passes):
    ses = dsn[:-4] + '.ses'
    if os.path.exists(ses): os.remove(ses)
    subprocess.run([JAVA, '-jar', FR, '-de', dsn, '-do', ses, '-mp', str(passes), '-mt', '1', '-dct', '1', '-da'], timeout=2400)
    return ses

def finish(ses):
    """importa el SES, anade rellenos GND exteriores, rellena y guarda"""
    b = pcbnew.LoadBoard(PCB)
    if not pcbnew.ImportSpecctraSES(b, ses):
        raise SystemExit('fallo al importar ' + ses)
    x0, y0, x1, y1 = outline_pts(b)
    b.GetDesignSettings().SetAuxOrigin(pcbnew.VECTOR2I(x0, y1))     # origen de fabricacion: esquina inf. izquierda
    add_zone(b, 'GND', pcbnew.F_Cu, 1, 'GND_TOP', full=True)
    add_zone(b, 'GND', pcbnew.B_Cu, 1, 'GND_BOT', full=True)
    pcbnew.ZONE_FILLER(b).Fill(b.Zones())
    pcbnew.SaveBoard(PCB, b)
    print('guardado', PCB, 'pistas', len(b.GetTracks()))

if __name__ == '__main__':
    step = sys.argv[1] if len(sys.argv) > 1 else 'all'
    if step in ('prepare', 'all'):
        dsn = prepare(); print('DSN', dsn)
    if step == 'all':
        ses = run_freerouting(os.path.join(WORK, 'Euterpe.dsn'), PASSES)
    if step in ('finish', 'all'):
        finish(os.path.join(WORK, 'Euterpe.ses'))
        # remates en procesos aparte (cada uno guarda la placa): vias a plano pendientes y huecos
        here = os.path.dirname(os.path.abspath(__file__))
        for sc in ('fanout.py', 'close_gaps.py'):
            subprocess.run([sys.executable, os.path.join(here, sc)], timeout=1800)
