"""Compara cada huella KiCad con la huella EasyEDA/JLCPCB de su codigo LCSC
y calcula el giro y desplazamiento necesarios en el CPL.

Uso: python check_jlc_rotation.py <dir_json_easyeda> [--fix]
  Los JSON son https://easyeda.com/api/products/<LCSC>/components?version=6.4.19.5
  --fix reescribe fabricacion/CPL_JLCPCB.csv con rotacion y posicion corregidas.
"""
import sys, os, json, csv, math
import wx; wx.DisableAsserts()
import pcbnew

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PCB = os.path.join(ROOT, 'Euterpe.kicad_pcb')
BOM = os.path.join(ROOT, 'fabricacion', 'BOM_JLCPCB.csv')
CPL = os.path.join(ROOT, 'fabricacion', 'CPL_JLCPCB.csv')
MIL10 = 0.254  # unidad EasyEDA = 10 mil


def easyeda_pads(path):
    if not os.path.exists(path):   # descarga y cachea la huella JLCPCB del codigo LCSC
        import urllib.request
        code = os.path.splitext(os.path.basename(path))[0]
        url = 'https://easyeda.com/api/products/%s/components?version=6.4.19.5' % code
        data = urllib.request.urlopen(url, timeout=30).read()
        open(path, 'wb').write(data)
    d = json.load(open(path, encoding='utf-8'))['result']['packageDetail']
    ds = d['dataStr']
    ox, oy = float(ds['head']['x']), float(ds['head']['y'])
    pads = {}
    for s in ds['shape']:
        if not s.startswith('PAD~'):
            continue
        f = s.split('~')
        x, y, num = float(f[2]), float(f[3]), f[8]
        # y-arriba, mm, relativo al origen
        pads.setdefault(num, []).append(((x - ox) * MIL10, -(y - oy) * MIL10))
    return d['title'], pads


def kicad_pads(fp):
    pads = {}
    for p in fp.Pads():
        # fuera: taladros NPTH y sub-pads de pasta sin numero
        if p.GetNumber() == '' or p.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH:
            continue
        v = p.GetFPRelativePosition()
        pads.setdefault(p.GetNumber(), []).append((pcbnew.ToMM(v.x), -pcbnew.ToMM(v.y)))
    return pads


def rot(p, a):
    c, s = math.cos(math.radians(a)), math.sin(math.radians(a))
    return (p[0] * c - p[1] * s, p[0] * s + p[1] * c)


def match(kp, ep):
    """Busca a (0/90/180/270) y t tal que rot(kicad,a)+t ~= easyeda.
    Por numero de pad (robusto: traslacion candidata de cada pad, maximo de
    coincidencias) y despues verificacion geometrica de TODOS los pads."""
    common = [n for n in kp if n in ep and n != '' and len(kp[n]) == 1 and len(ep[n]) == 1]
    # pads repetidos (matrices de pad expuesto) difieren entre librerias: fuera de la geometria
    big = {n for n, v in list(kp.items()) + list(ep.items()) if len(v) >= 5}
    allk = [p for n, v in kp.items() if n not in big for p in v]
    alle = [p for n, v in ep.items() if n not in big for p in v]
    best = None
    for a in (0, 90, 180, 270):
        R = {n: rot(kp[n][0], a) for n in common}
        cands = [(ep[n][0][0] - R[n][0], ep[n][0][1] - R[n][1]) for n in common]
        if not cands:   # sin numeros comunes: alinear centroides
            ka = [rot(p, a) for p in allk]
            cands = [(sum(p[0] for p in alle) / len(alle) - sum(p[0] for p in ka) / len(ka),
                      sum(p[1] for p in alle) / len(alle) - sum(p[1] for p in ka) / len(ka))]
        ka0 = [rot(p, a) for p in allk]
        cb = lambda P: ((min(p[0] for p in P) + max(p[0] for p in P)) / 2, (min(p[1] for p in P) + max(p[1] for p in P)) / 2)
        ce, ck = cb(alle), cb(ka0)
        cands.append((ce[0] - ck[0], ce[1] - ck[1]))   # centro de caja de pads
        for t in cands:
            inl = [n for n in common if math.hypot(R[n][0] + t[0] - ep[n][0][0], R[n][1] + t[1] - ep[n][0][1]) < 0.3]
            if inl:   # afinar traslacion con los inliers
                t = (sum(ep[n][0][0] - R[n][0] for n in inl) / len(inl), sum(ep[n][0][1] - R[n][1] for n in inl) / len(inl))
            ka = [rot(p, a) for p in allk]
            # geometria: cada pad EasyEDA debe tener un pad KiCad cerca y viceversa
            ge = max(min(math.hypot(q[0] + t[0] - e[0], q[1] + t[1] - e[1]) for q in ka) for e in alle)
            gk = max(min(math.hypot(q[0] + t[0] - e[0], q[1] + t[1] - e[1]) for e in alle) for q in ka)
            key = (len(inl), -max(ge, gk))
            if best is None or key > best[0]:
                best = (key, a, max(ge, gk), t[0], t[1], len(inl))
    _, a, err, tx, ty, ninl = best
    return common, ninl, (a, err, tx, ty)


def main():
    jdir = sys.argv[1]
    fix = '--fix' in sys.argv
    b = pcbnew.LoadBoard(PCB)
    fps = {f.GetReference(): f for f in b.GetFootprints()}
    lcsc = {}
    for r in csv.DictReader(open(BOM, encoding='utf-8')):
        for d in r['Designator'].split(','):
            lcsc[d.strip()] = r['LCSC Part #']
    rows = list(csv.DictReader(open(CPL, encoding='utf-8')))
    out, problems = [], []
    ax = b.GetDesignSettings().GetAuxOrigin()
    for r in rows:
        ref = r['Designator']
        fp = fps[ref]
        title, ep = easyeda_pads(os.path.join(jdir, lcsc[ref] + '.json'))
        kp = kicad_pads(fp)
        common, ninl, best = match(kp, ep)
        a, err, tx, ty = best
        # EasyEDA(0) = KiCad girado a  -> rotacion JLC = rot_kicad - a
        # se parte SIEMPRE de la placa (no del CPL) para que --fix sea idempotente
        rk = fp.GetOrientationDegrees()
        rj = (rk - a) % 360
        if rj > 180:
            rj -= 360
        # desplazamiento: origen EasyEDA respecto al origen KiCad, en coords de placa
        # punto origen EasyEDA en coords locales KiCad (y-arriba): rot(-t, -a)
        o = rot((-tx, -ty), -a)
        og = rot(o, rk)            # a placa (y-arriba)
        x = pcbnew.ToMM(fp.GetPosition().x - ax.x) + og[0]
        y = -pcbnew.ToMM(fp.GetPosition().y - ax.y) + og[1]  # CPL: y-arriba, origen abajo-izq
        shift = math.hypot(*og)
        flag = ''
        if err > 0.35 or ninl < len(common) - 2:
            flag = 'REVISAR'
            problems.append(ref)
        elif a != 0 or shift > 0.05:
            flag = 'CORREGIDO'
        print(f'{ref:5s} {lcsc[ref]:10s} {title[:34]:34s} num={ninl:2d}/{len(common):2d} '
              f'giro={a:3d} geo={err:.2f} desp={shift:.2f}mm rotCPL {rk:7.1f}->{rj:7.1f} {flag}')
        out.append({'Designator': ref, 'Mid X': f'{x:.4f}mm', 'Mid Y': f'{y:.4f}mm',
                    'Layer': r['Layer'], 'Rotation': f'{rj:.6f}'})
    # comprobacion extremo a extremo, independiente de los convenios de signo:
    # colocar la huella EasyEDA con la fila corregida y medir cada pad contra
    # los pads reales de la placa
    worst = 0.0
    for o in out:
        ref = o['Designator']
        _, ep = easyeda_pads(os.path.join(jdir, lcsc[ref] + '.json'))
        real = [(pcbnew.ToMM(p.GetPosition().x - ax.x), -pcbnew.ToMM(p.GetPosition().y - ax.y))
                for p in fps[ref].Pads()
                if p.GetNumber() != '' and p.GetAttribute() != pcbnew.PAD_ATTRIB_NPTH]
        X, Y, A = float(o['Mid X'][:-2]), float(o['Mid Y'][:-2]), float(o['Rotation'])
        d = []
        for n, v in ep.items():
            if len(v) >= 5:        # matrices de pad expuesto
                continue
            for pv in v:
                q = rot(pv, A)
                d.append(min(math.hypot(X + q[0] - r[0], Y + q[1] - r[1]) for r in real))
        e = max(d) if d else 0.0
        worst = max(worst, e)
        if e > 0.3:
            problems.append(ref + '(E2E %.2f mm)' % e)
    print(f'\nE2E: peor desviacion pad JLC -> pad real = {worst:.2f} mm')
    print('A REVISAR A MANO:', problems or 'ninguna')
    if problems:
        sys.exit(1)
    if fix:
        with open(CPL, 'w', newline='', encoding='utf-8') as f:
            w = csv.DictWriter(f, fieldnames=['Designator', 'Mid X', 'Mid Y', 'Layer', 'Rotation'])
            w.writeheader(); w.writerows(out)
        print('CPL reescrito:', CPL)


if __name__ == '__main__':
    main()
