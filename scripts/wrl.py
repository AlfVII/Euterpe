# -*- coding: utf-8 -*-
"""Escritura de modelos VRML para KiCad (1 unidad VRML = 2.54 mm)."""
import numpy as np

def box_mesh(x0, y0, z0, x1, y1, z1):
    v = np.array([[x0, y0, z0], [x1, y0, z0], [x1, y1, z0], [x0, y1, z0],
                  [x0, y0, z1], [x1, y0, z1], [x1, y1, z1], [x0, y1, z1]], float)
    f = np.array([[0, 2, 1], [0, 3, 2], [4, 5, 6], [4, 6, 7], [0, 1, 5], [0, 5, 4],
                  [1, 2, 6], [1, 6, 5], [2, 3, 7], [2, 7, 6], [3, 0, 4], [3, 4, 7]])
    return v, f

def write_wrl(path, parts):
    """parts: lista de (verts Nx3 en mm, tris Mx3, (r,g,b), transparencia, brillo)"""
    out = ['#VRML V2.0 utf8\n']
    for v, f, col, tr, *rest in parts:
        shin = rest[0] if rest else 0.3
        v = np.asarray(v) / 2.54
        pts = ',\n'.join('%.4f %.4f %.4f' % tuple(p) for p in v)
        idx = ',\n'.join('%d,%d,%d,-1' % tuple(t) for t in f)
        out.append('Shape {\n appearance Appearance { material Material { diffuseColor %.3f %.3f %.3f '
                   'specularColor 0.25 0.25 0.25 shininess %.2f transparency %.2f } }\n'
                   ' geometry IndexedFaceSet { creaseAngle 0.5 solid FALSE coord Coordinate { point [\n%s] }\n'
                   ' coordIndex [\n%s] }\n}\n' % (col[0], col[1], col[2], shin, tr, pts, idx))
    open(path, 'w').write(''.join(out))

def write_stl(path, v, f):
    v = np.asarray(v, np.float32); f = np.asarray(f)
    tri = v[f]
    n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
    n /= (np.linalg.norm(n, axis=1, keepdims=True) + 1e-12)
    with open(path, 'wb') as fh:
        fh.write(b'Euterpe'.ljust(80, b' '))
        fh.write(np.uint32(len(f)).tobytes())
        rec = np.zeros(len(f), dtype=[('n', '<f4', 3), ('v', '<f4', (3, 3)), ('a', '<u2')])
        rec['n'] = n; rec['v'] = tri
        fh.write(rec.tobytes())
