"""Mini lector/escritor de S-expressions de KiCad que conserva que tokens iban entre comillas."""
import re, copy
_TOK = re.compile(r'\(|\)|"(?:[^"\\]|\\.)*"|[^\s()]+')

class Q(str):
    """cadena que iba entre comillas"""

def parse(txt):
    stack = [[]]
    for t in _TOK.findall(txt):
        if t == '(':
            stack.append([])
        elif t == ')':
            x = stack.pop(); stack[-1].append(x)
        elif t.startswith('"'):
            stack[-1].append(Q(t[1:-1].replace('\\"', '"').replace('\\\\', '\\')))
        else:
            stack[-1].append(t)
    return stack[0][0]

def q(s):
    return '"' + str(s).replace('\\', '\\\\').replace('"', '\\"') + '"'

def dump(node):
    if isinstance(node, list):
        return '(' + ' '.join(dump(c) for c in node) + ')'
    if isinstance(node, Q):
        return q(node)
    return str(node)

def find(node, key):
    return [c for c in node if isinstance(c, list) and c and c[0] == key]

def first(node, key):
    r = find(node, key); return r[0] if r else None

LIB = "C:/Program Files/KiCad/9.0/share/kicad/symbols/"
_cache = {}

def libsyms(lib):
    if lib not in _cache:
        root = parse(open(LIB + lib + ".kicad_sym", encoding="utf8").read())
        _cache[lib] = {s[1]: s for s in find(root, 'symbol')}
    return _cache[lib]

def flat_symbol(lib, name):
    """devuelve el simbolo (aplanando 'extends') renombrado a 'lib:name' para lib_symbols del esquema"""
    s = libsyms(lib)[name]
    ext = first(s, 'extends')
    if ext:
        base = copy.deepcopy(flat_symbol(lib, ext[1]))
        bname = ext[1]
        props = find(s, 'property')
        out = [base[0], Q(lib + ':' + name)]
        for c in base[2:]:
            if isinstance(c, list) and c and c[0] == 'property':
                continue
            if isinstance(c, list) and c and c[0] == 'symbol':
                c = copy.deepcopy(c); c[1] = Q(str(c[1]).replace(bname.split(':')[-1], name, 1))
            out.append(c)
        # propiedades del derivado, insertadas tras los flags
        idx = next(i for i, c in enumerate(out) if isinstance(c, list) and c and c[0] == 'symbol')
        for pr in reversed(props):
            out.insert(idx, copy.deepcopy(pr))
        return out
    s = copy.deepcopy(s); s[1] = Q(lib + ':' + name)
    return s

def pins(lib, name):
    s = flat_symbol(lib, name)
    out = []
    def walk(n, unit):
        for c in n:
            if isinstance(c, list):
                if c and c[0] == 'pin':
                    at = first(c, 'at'); nm = first(c, 'name'); num = first(c, 'number')
                    hidden = 'hide' in c or any(isinstance(x, list) and x[:2] == ['hide', 'yes'] for x in c)
                    out.append(dict(num=str(num[1]), name=str(nm[1]), type=c[1], x=float(at[1]), y=float(at[2]),
                                    rot=float(at[3]) if len(at) > 3 else 0, len=float(first(c, 'length')[1]), hidden=hidden))
                elif c and c[0] == 'symbol':
                    walk(c, c[1])
    walk(s, None)
    return out
