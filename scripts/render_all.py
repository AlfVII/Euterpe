# -*- coding: utf-8 -*-
"""Genera las vistas 3D: PCB sola, aparato montado con carcasa, y despiece."""
import os, sys, subprocess
try:                      # sin ventanas 'wxWidgets Debug Alert' (asserts internos de KiCad) que paran el script
    import wx; wx.DisableAsserts()
except Exception:
    pass
import pcbnew
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gen_pcb

PRJ = gen_pcb.PRJ
R = os.path.join(PRJ, 'renders')
CLI = r'C:\Program Files\KiCad\9.0\bin\kicad-cli.exe'
os.makedirs(R, exist_ok=True)

def board_with(model, name, opacity=1.0, battery=True):
    os.environ.pop('SIN_BATERIA', None)
    if not battery: os.environ['SIN_BATERIA'] = '1'
    def asm(board):
        if model:
            fp = gen_pcb.mech_fp(board, 'CARCASA', gen_pcb.MX(gen_pcb.W / 2), gen_pcb.H / 2)
            gen_pcb.add_model(fp, model, opacity=opacity)
    b = gen_pcb.build(asm)
    path = os.path.join(PRJ, '_' + name + '.kicad_pcb')     # mismo directorio -> ${KIPRJMOD}/3d funciona
    pcbnew.SaveBoard(path, b)
    return path

def render(pcb, out, side='top', rot=None, zoom=1.0, w=1800, h=1200):
    cmd = [CLI, 'pcb', 'render', '--side', side, '--quality', 'high', '--background', 'opaque',
           '-w', str(w), '-h', str(h), '--zoom', str(zoom), '--perspective', '-o', os.path.join(R, out)]
    if rot: cmd.append('--rotate=' + rot)
    cmd.append(pcb)
    r = subprocess.run(cmd, capture_output=True, text=True)
    print(out, 'OK' if r.returncode == 0 else r.stdout[-300:] + r.stderr[-300:])

if __name__ == '__main__':
    p0 = board_with(None, 'vista_pcb', battery=False)
    render(p0, '01_pcb_cara_componentes.png', 'top', zoom=1.1)
    render(p0, '02_pcb_cara_pantalla.png', 'bottom', zoom=1.1)
    render(p0, '03_pcb_iso.png', 'top', '320,0,335', 0.95)
    p1 = board_with('carcasa.wrl', 'vista_montado')
    render(p1, '04_montado_frente.png', 'bottom', zoom=1.1)
    render(p1, '05_montado_iso_frente.png', 'bottom', '325,0,330', 0.95)
    render(p1, '06_montado_trasera.png', 'top', zoom=1.1)
    render(p1, '07_montado_canto_usb.png', 'bottom', '285,0,0', 1.0)
    render(p1, '09_montado_iso_trasera.png', 'top', '325,0,30', 0.95)
    render(p1, '11_mascara_detalle.png', 'top', '335,0,20', 2.2)
    render(p1, '10_canto_superior_botones.png', 'back', zoom=1.0)
    p2 = board_with('carcasa_explotada.wrl', 'vista_despiece')
    render(p2, '08_despiece.png', 'bottom', '300,0,330', 0.6)
    for f in os.listdir(PRJ):
        if f.startswith('_vista') and f.endswith('.kicad_pcb'):
            os.remove(os.path.join(PRJ, f))
