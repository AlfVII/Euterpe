# -*- coding: utf-8 -*-
"""Genera los archivos para JLCPCB en fabricacion/:
  gerbers/ (+ taladros) y Euterpe_gerbers.zip, BOM_JLCPCB.csv, CPL_JLCPCB.csv, Esquema PDF.
Uso: python scripts/fab_jlcpcb.py   (python normal; llama a kicad-cli)"""
import os, sys, subprocess, shutil, zipfile, csv

PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
CLI = r'C:\Program Files\KiCad\9.0\bin\kicad-cli.exe'
KPY = r'C:\Program Files\KiCad\9.0\bin\python.exe'
BOMTOOL = os.path.expanduser(r'~\.claude\skills\bom\scripts\translate_bom_pnp.py')
PCB = os.path.join(PRJ, 'Euterpe.kicad_pcb'); SCH = os.path.join(PRJ, 'Euterpe.kicad_sch')
OUT = os.path.join(PRJ, 'fabricacion'); GER = os.path.join(OUT, 'gerbers')

def run(cmd):
    r = subprocess.run(cmd, capture_output=True, text=True)
    if r.returncode:
        print(r.stdout, r.stderr); raise SystemExit('fallo: ' + ' '.join(cmd[:4]))
    return r.stdout

def main():
    shutil.rmtree(GER, ignore_errors=True); os.makedirs(GER)
    layers = 'F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts'
    run([CLI, 'pcb', 'export', 'gerbers', '--layers', layers, '--subtract-soldermask', '--no-x2',
         '--use-drill-file-origin', '-o', GER + os.sep, PCB])
    run([CLI, 'pcb', 'export', 'drill', '--format', 'excellon', '--excellon-units', 'mm',
         '--excellon-oval-format', 'alternate', '--drill-origin', 'plot', '--generate-map', '--map-format', 'gerberx2',
         '-o', GER + os.sep, PCB])
    z = os.path.join(OUT, 'Euterpe_gerbers.zip')
    with zipfile.ZipFile(z, 'w', zipfile.ZIP_DEFLATED) as zf:
        for f in sorted(os.listdir(GER)):
            zf.write(os.path.join(GER, f), f)
    print('gerbers:', len(os.listdir(GER)), 'archivos ->', z)

    bom_k = os.path.join(OUT, 'bom_kicad.csv')
    run([CLI, 'sch', 'export', 'bom', '--fields', 'Reference,Value,Footprint,LCSC,MPN,${QUANTITY}',
         '--labels', 'Reference,Value,Footprint,LCSC,MPN,Qty', '--group-by', 'Value,Footprint,LCSC',
         '--exclude-dnp', '-o', bom_k, SCH])
    bom_j = os.path.join(OUT, 'BOM_JLCPCB.csv')
    run([sys.executable, BOMTOOL, 'bom', bom_k, '-o', bom_j])
    # JLCPCB marca como duplicado un mismo codigo LCSC en varias lineas
    # (J3/J8, J4/J9, SW1/SW4/SW5, SW2/SW3): fusionar por codigo LCSC
    rows = list(csv.DictReader(open(bom_j, encoding='utf-8')))
    fields = list(rows[0].keys())
    merged = {}
    for r in rows:
        k = r['LCSC Part #']
        if k in merged:
            m = merged[k]
            m['Designator'] += ',' + r['Designator']
            m['Quantity'] = str(int(m['Quantity']) + int(r['Quantity']))
            if r['Comment'] not in m['Comment'].split(' / '):
                m['Comment'] += ' / ' + r['Comment']
        else:
            merged[k] = dict(r)
    with open(bom_j, 'w', newline='', encoding='utf-8') as f:
        w = csv.DictWriter(f, fieldnames=fields)
        w.writeheader(); w.writerows(merged.values())
    print('BOM:', len(rows), 'lineas ->', len(merged), 'tras fusionar por LCSC')
    pos_k = os.path.join(OUT, 'posiciones_kicad.csv')
    run([CLI, 'pcb', 'export', 'pos', '--side', 'front', '--format', 'csv', '--units', 'mm',
         '--exclude-dnp', '--use-drill-file-origin', '-o', pos_k, PCB])
    cpl_j = os.path.join(OUT, 'CPL_JLCPCB.csv')
    run([sys.executable, BOMTOOL, 'pnp', pos_k, '-o', cpl_j, '--units', 'mm', '--bom', bom_j])
    # comprobacion de paridad BOM <-> CPL
    bom_refs = set()
    for row in csv.DictReader(open(bom_j, encoding='utf-8')):
        bom_refs |= {r.strip() for r in row['Designator'].split(',')}
    cpl_refs = {row['Designator'] for row in csv.DictReader(open(cpl_j, encoding='utf-8'))}
    print('BOM refs', len(bom_refs), 'CPL refs', len(cpl_refs))
    print('en BOM y no en CPL:', sorted(bom_refs - cpl_refs) or 'ninguno')
    print('en CPL y no en BOM:', sorted(cpl_refs - bom_refs) or 'ninguno')
    # giro/desplazamiento contra las huellas reales de JLCPCB (EasyEDA) + verificacion pad a pad
    run([KPY, os.path.join(PRJ, 'scripts', 'check_jlc_rotation.py'),
         os.path.join(PRJ, 'scripts', 'jlc_footprints'), '--fix'])
    run([CLI, 'sch', 'export', 'pdf', '-o', os.path.join(PRJ, 'Esquema_Euterpe.pdf'), SCH])

if __name__ == '__main__':
    main()
