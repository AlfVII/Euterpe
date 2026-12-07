# -*- coding: utf-8 -*-
"""Genera el esquema Euterpe.kicad_sch (estilo 'etiquetas de red') a partir de parts.py,
enlazado con la PCB por UUID, y el .kicad_pro."""
import os, sys, uuid, json
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from parts import P
from sexp import flat_symbol, pins, dump, q, find

PRJ = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
NAME = 'Euterpe'
UU = lambda k: str(uuid.uuid5(uuid.NAMESPACE_URL, 'reproductor-mp3-bt/' + k))
ROOT = UU('root-sheet')
_n = [0]
def nid():
    _n[0] += 1; return UU('item-%d' % _n[0])

G = 2.54
snap = lambda v: round(v / G) * G
FONT = '(effects (font (size 1.27 1.27))%s)'

GROUPS = [('PWR', 'ALIMENTACION: USB-C, cargador LiPo BQ24075, 3.3 V TPS63031, encendido'),
          ('UI', 'BOTONES: encendido (USB o boton), RESET, BOOT (DFU por USB-C)'),
          ('MCU', 'MICROCONTROLADOR STM32F412RET6 + relojes + SWD (Tag-Connect)'),
          ('MEM', 'MEMORIA: microSD interna (SDIO 4 bits)'),
          ('BT', 'BLUETOOTH: ESP32-WROOM-32E (A2DP hacia los cascos, audio por I2S)'),
          ('LCD', 'PANTALLA 2.8" IPS ST7789 (SPI) + TACTIL FT6336U (I2C). PINOUT FPC PROVISIONAL'),
          ('MEC', 'MECANICA')]

def lib_of(sym):
    return sym.split(':')

def label_len(net):
    return 1.05 * len(net) + 4.0

def sym_geom(p):
    lib, name = lib_of(p['sym'])
    ps = pins(lib, name)
    xs = [q_['x'] for q_ in ps] + [0]; ys = [-q_['y'] for q_ in ps] + [0]
    x0, x1, y0, y1 = min(xs), max(xs), min(ys), max(ys)
    for q_ in ps:
        net = p['nets'].get(q_['num'])
        L = label_len(net) if net else 2
        px, py = q_['x'], -q_['y']
        r = int(q_['rot']) % 360
        if r == 0: x0 = min(x0, px - L)
        elif r == 180: x1 = max(x1, px + L)
        elif r == 90: y1 = max(y1, py + L)
        else: y0 = min(y0, py - L)
    return ps, (x0 - 3, y0 - 5, x1 + 3, y1 + 5)

def main():
    items = []
    libs = {}
    used_flags = 0
    # ---- colocacion por grupos (estanterias)
    X0, Y0, WMAX = 25.4, 30.0, 800.0
    y = Y0
    placed = []
    for g, title in GROUPS:
        grp = [p for p in P if p['group'] == g]
        if not grp: continue
        items.append('(text %s (exclude_from_sim no) (at %.2f %.2f 0) (effects (font (size 3 3) (thickness 0.6) bold) (justify left bottom)) (uuid %s))'
                     % (q(title), X0, y + 4, q(nid())))
        y += 8; x = X0; rowh = 0
        for p in grp:
            ps, (bx0, by0, bx1, by1) = sym_geom(p)
            w, h = bx1 - bx0, by1 - by0
            if x + w > X0 + WMAX:
                x = X0; y += rowh + 4; rowh = 0
            sx, sy = snap(x - bx0), snap(y - by0)
            placed.append((p, ps, sx, sy))
            x += w + 4; rowh = max(rowh, h)
        y += rowh + 14

    for p, ps, sx, sy in placed:
        lib, name = lib_of(p['sym'])
        key = p['sym']
        if key not in libs:
            libs[key] = flat_symbol(lib, name)
        node = libs[key]
        # propiedades con la posicion de la libreria
        props = {pr[1]: pr for pr in find(node, 'property')}
        def prop(nm, val, hide=False):
            pr = props.get(nm)
            if pr is not None:
                at = [c for c in pr if isinstance(c, list) and c and c[0] == 'at'][0]
                ax, ay = sx + float(at[1]), sy - float(at[2])
            else:
                ax, ay = sx, sy
            return '(property %s %s (at %.2f %.2f 0) %s)' % (q(nm), q(val), ax, ay,
                    FONT % (' (hide yes)' if hide else ''))
        u = UU(p['ref'])
        pl = [prop('Reference', p['ref']), prop('Value', p['value']), prop('Footprint', p['fp'], True),
              prop('Datasheet', '', True), prop('Description', p.get('desc', ''), True)]
        if p['lcsc']: pl.append(prop('LCSC', p['lcsc'], True))
        if p['mpn']: pl.append(prop('MPN', p['mpn'], True))
        pins_txt = ' '.join('(pin %s (uuid %s))' % (q(pn), q(UU(p['ref'] + '/pin/' + pn)))
                            for pn in sorted({x['num'] for x in ps}))
        mech = p['ref'].startswith('H') or p['ref'] in ('J6', 'J7')
        items.append('(symbol (lib_id %s) (at %.2f %.2f 0) (unit 1) (exclude_from_sim no) (in_bom %s) (on_board yes) (dnp no) '
                     '(uuid %s) %s %s (instances (project %s (path %s (reference %s) (unit 1)))))'
                     % (q(key), sx, sy, 'no' if mech else 'yes', q(u), ' '.join(pl), pins_txt, q(NAME), q('/' + ROOT), q(p['ref'])))
        # etiquetas por pin
        seen = {}
        for x in ps:
            px, py = round(sx + x['x'], 3), round(sy - x['y'], 3)
            net = p['nets'].get(x['num'])
            if x['num'] not in p['nets'] and p['nets']:
                raise SystemExit('pin %s de %s sin asignar en parts.py' % (x['num'], p['ref']))
            k = (px, py)
            if k in seen:
                assert seen[k] == net or net is None or seen[k] is None, ('pines apilados con redes distintas', p['ref'], x['num'])
                if seen[k] is not None or net is None: continue
            seen[k] = net
            if net is None:
                items.append('(no_connect (at %.2f %.2f) (uuid %s))' % (px, py, q(nid())))
                continue
            r = int(x['rot']) % 360
            ang = {0: 180, 180: 0, 90: 270, 270: 90}[r]
            just = 'left' if ang in (0, 90) else 'right'
            items.append('(global_label %s (shape passive) (at %.2f %.2f %d) (fields_autoplaced yes) '
                         '(effects (font (size 1.27 1.27)) (justify %s)) (uuid %s) '
                         '(property "Intersheetrefs" "${INTERSHEET_REFS}" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes))))'
                         % (q(net), px, py, ang, just, q(nid()), px, py))

    # PWR_FLAG para las redes de alimentacion
    flag = flat_symbol('power', 'PWR_FLAG'); libs['power:PWR_FLAG'] = flag
    fx = 25.4
    fy = snap(y + 10)
    items.append('(text "Banderas de alimentacion (ERC)" (exclude_from_sim no) (at %.2f %.2f 0) (effects (font (size 2 2)) (justify left bottom)) (uuid %s))' % (fx, fy - 6, q(nid())))
    for i, net in enumerate(['GND', 'VBUS', 'PWR_EN']):
        x = snap(fx + i * 30); u = nid()
        items.append('(symbol (lib_id "power:PWR_FLAG") (at %.2f %.2f 0) (unit 1) (exclude_from_sim no) (in_bom yes) (on_board yes) (dnp no) (uuid %s) '
                     '(property "Reference" "#FLG0%d" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes))) '
                     '(property "Value" "PWR_FLAG" (at %.2f %.2f 0) %s) (property "Footprint" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes))) '
                     '(property "Datasheet" "" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes))) (pin "1" (uuid %s)) '
                     '(instances (project %s (path %s (reference "#FLG0%d") (unit 1)))))'
                     % (x, fy, q(u), i + 1, x, fy - 6, x, fy - 3.8, FONT % '', x, fy, x, fy, q(nid()), q(NAME), q('/' + ROOT), i + 1))
        items.append('(global_label %s (shape passive) (at %.2f %.2f 270) (fields_autoplaced yes) (effects (font (size 1.27 1.27)) (justify right)) (uuid %s) '
                     '(property "Intersheetrefs" "${INTERSHEET_REFS}" (at %.2f %.2f 0) (effects (font (size 1.27 1.27)) (hide yes))))'
                     % (q(net), x, fy, q(nid()), x, fy))

    notes = ['NOTAS DE DISENO',
             '1) Primera programacion SIN SOLDAR: con USB-C enchufado la placa se alimenta sola (D1: VBUS->PWR_EN).',
             '   Mantener BOOT (SW3) + pulsar RESET (SW2) -> STM32 en modo DFU por USB-C (STM32CubeProgrammer).',
             '   Plan B: Tag-Connect TC2030 J6 (SWD, ST-Link). ESP32: puente UART via STM32 o J7 (TC2030).',
             '2) Encendido: boton (D1) o USB (D1) activan el TPS63031; el MCU se mantiene con PWR_HOLD (D4). Apagar: el MCU suelta PWR_HOLD.',
             '3) Audio: STM32 decodifica MP3 -> I2S2 (PB10/PB12/PB15) -> ESP32 (A2DP source, SBC) -> cascos Bluetooth.',
             '4) Pantalla DUOWEISI IPS HP28030-DCT (ST7789V SPI + GT911 I2C, addr 0x5D/0x14). Pinout J3/J4 del fabricante; comprobar paso del FPC (0.5 mm) al recibirla.',
             '5) Fabricacion JLCPCB: 4 capas, montaje Economic a una cara (TOP). Campo LCSC en cada simbolo.']
    for i, t in enumerate(notes):
        items.append('(text %s (exclude_from_sim no) (at 450 %.2f 0) (effects (font (size %s)) (justify left bottom)) (uuid %s))'
                     % (q(t), fy - 6 + i * 4.5, '2 2' if i == 0 else '1.6 1.6', q(nid())))

    out = ['(kicad_sch (version 20250114) (generator "eeschema") (generator_version "9.0")',
           '(uuid %s)' % q(ROOT), '(paper "A0")',
           '(title_block (title "Euterpe - Reproductor MP3 Bluetooth") (date "2026-12-07") (rev "1") '
           '(company "Proyecto de Navidad") (comment 1 "STM32F412 + ESP32 A2DP + microSD + 2.8in IPS tactil"))',
           '(lib_symbols ' + ' '.join(dump(v) for v in libs.values()) + ')']
    out += items
    out.append('(sheet_instances (path "/" (page "1")))')
    out.append('(embedded_fonts no))')
    open(os.path.join(PRJ, NAME + '.kicad_sch'), 'w', encoding='utf8').write('\n'.join(out))

    pro = {"meta": {"filename": NAME + ".kicad_pro", "version": 3},
           "board": {"design_settings": {"defaults": {}, "rules": {"min_clearance": 0.1, "min_track_width": 0.1,
                     "min_via_diameter": 0.3, "min_through_hole_diameter": 0.15, "min_copper_edge_clearance": 0.3}}},
           "sheets": [[ROOT, "Root"]], "text_variables": {}}
    pf = os.path.join(PRJ, NAME + '.kicad_pro')
    if os.path.exists(pf):          # conservar reglas y clases de red que guardo el rutado (route.py)
        try:
            old = json.load(open(pf))
            old.setdefault('meta', {}).update(pro['meta']); old['sheets'] = pro['sheets']
            pro = old
        except ValueError:
            pass
    json.dump(pro, open(pf, 'w'), indent=2)
    print('esquema OK,', len(placed), 'simbolos')

if __name__ == '__main__':
    main()
