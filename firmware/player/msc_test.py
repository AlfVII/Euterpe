#!/usr/bin/env python3
"""Prueba del disco USB del reproductor sin controlador usb-storage (WSL no lo trae): habla Bulk-Only/SCSI
directamente con libusb (ctypes). No cambia el contenido de la tarjeta: las escrituras vuelven a poner lo que habia.
    python3 msc_test.py"""
import ctypes, ctypes.util, struct, sys, time

lib = ctypes.CDLL(ctypes.util.find_library('usb-1.0') or 'libusb-1.0.so.0')
lib.libusb_open_device_with_vid_pid.restype = ctypes.c_void_p
lib.libusb_open_device_with_vid_pid.argtypes = [ctypes.c_void_p, ctypes.c_uint16, ctypes.c_uint16]
for f in ('libusb_claim_interface', 'libusb_release_interface', 'libusb_detach_kernel_driver', 'libusb_clear_halt'):
    getattr(lib, f).argtypes = [ctypes.c_void_p, ctypes.c_int]
lib.libusb_bulk_transfer.argtypes = [ctypes.c_void_p, ctypes.c_ubyte, ctypes.c_void_p, ctypes.c_int,
                                     ctypes.POINTER(ctypes.c_int), ctypes.c_uint]
lib.libusb_control_transfer.argtypes = [ctypes.c_void_p, ctypes.c_uint8, ctypes.c_uint8, ctypes.c_uint16,
                                        ctypes.c_uint16, ctypes.c_void_p, ctypes.c_uint16, ctypes.c_uint]
lib.libusb_init(None)
h = lib.libusb_open_device_with_vid_pid(None, 0x1209, 0x0001)
if not h:
    sys.exit('no encuentro 1209:0001')
lib.libusb_detach_kernel_driver(h, 3)
r = lib.libusb_claim_interface(h, 3)
assert r == 0, f'claim {r}'
EP_OUT, EP_IN = 0x03, 0x83
tag = 1

def bulk(ep, data_or_len, timeout=5000):
    n = ctypes.c_int()
    if ep & 0x80:
        buf = ctypes.create_string_buffer(data_or_len)
        r = lib.libusb_bulk_transfer(h, ep, buf, data_or_len, ctypes.byref(n), timeout)
        return r, buf.raw[:n.value]
    buf = ctypes.create_string_buffer(bytes(data_or_len), len(data_or_len))
    r = lib.libusb_bulk_transfer(h, ep, buf, len(data_or_len), ctypes.byref(n), timeout)
    return r, n.value

def scsi(cb, data_in=0, data_out=b''):
    global tag
    tag += 1
    dlen = data_in or len(data_out)
    flags = 0x80 if data_in else 0
    cbw = struct.pack('<4sIIBBB', b'USBC', tag, dlen, flags, 0, len(cb)) + bytes(cb).ljust(16, b'\0')
    r, n = bulk(EP_OUT, cbw)
    assert r == 0 and n == 31, f'CBW r={r} n={n}'
    data = b''
    if data_in:
        r, data = bulk(EP_IN, data_in)
        if r == -9:                                   # STALL: limpiar y seguir con el CSW
            lib.libusb_clear_halt(h, EP_IN)
        elif r:
            raise RuntimeError(f'datos IN r={r}')
    elif data_out:
        r, n = bulk(EP_OUT, data_out)
        if r == -9:
            lib.libusb_clear_halt(h, EP_OUT)
        elif r:
            raise RuntimeError(f'datos OUT r={r}')
    r, csw = bulk(EP_IN, 13)
    if r == -9:
        lib.libusb_clear_halt(h, EP_IN)
        r, csw = bulk(EP_IN, 13)
    assert r == 0 and len(csw) == 13, f'CSW r={r} len={len(csw)}'
    sig, t, residue, status = struct.unpack('<4sIIB', csw)
    assert sig == b'USBS' and t == tag, f'CSW malo {csw.hex()}'
    return status, residue, data

def read10(lba, n):
    return scsi(struct.pack('>BBIBHB', 0x28, 0, lba, 0, n, 0), data_in=512 * n)

def write10(lba, data):
    return scsi(struct.pack('>BBIBHB', 0x2A, 0, lba, 0, len(data) // 512, 0), data_out=data)

ok = True
def check(name, cond, extra=''):
    global ok
    ok &= bool(cond)
    print(f"{'OK ' if cond else 'MAL'} {name} {extra}")

st, _, d = scsi([0x12, 0, 0, 0, 36, 0], data_in=36)
check('INQUIRY', st == 0 and len(d) == 36, repr(d[8:36].decode(errors='replace')))
st, _, _ = scsi([0x00] + [0] * 5)
check('TEST UNIT READY', st == 0)
st, _, d = scsi([0x25] + [0] * 9, data_in=8)
last, bs = struct.unpack('>II', d)
check('READ CAPACITY', st == 0 and bs == 512, f'{(last + 1) * 512 / 1e9:.1f} GB')
st, _, d = scsi([0x1A, 0, 0x3F, 0, 192, 0], data_in=192)
check('MODE SENSE(6)', st == 0 and len(d) == 4, f'protegido contra escritura: {bool(d[2] & 0x80)}')
st, _, _ = scsi([0xFF] + [0] * 5)
st2, _, d = scsi([0x03, 0, 0, 0, 18, 0], data_in=18)
check('comando desconocido -> error + REQUEST SENSE', st == 1 and st2 == 0 and d[2] == 5 and d[12] == 0x20)
st, _, d = scsi([0x12, 0, 0, 0, 255, 0], data_in=255)   # pide mas de lo que hay: respuesta corta
check('INQUIRY pidiendo 255 (respuesta corta)', st == 0 and len(d) == 36)

st, _, mbr = read10(0, 1)
check('READ bloque 0 (firma 55AA)', st == 0 and mbr[510:512] == b'\x55\xAA')

t = time.time(); n = 0
for k in range(16):
    st, _, d = read10(2048 + 128 * k, 128); n += len(d)
    if st: break
dt = time.time() - t
check('lectura 1 MB', st == 0 and n == 16 * 65536, f'{n / dt / 1024:.0f} KB/s')

lba = last - 4096                                         # cerca del final de la tarjeta (vacia)
st, _, orig = read10(lba, 128)
assert st == 0
t = time.time()
st, res, _ = write10(lba, orig)                            # reescribir lo mismo
dt = time.time() - t
check('WRITE 64 KB (mismos datos)', st == 0 and res == 0, f'{65536 / dt / 1024:.0f} KB/s')
pat = bytes((i * 7 + 3) & 0xFF for i in range(512 * 8))
st, _, _ = write10(lba, pat)
st2, _, back = read10(lba, 8)
check('WRITE + READ de un patron', st == 0 and st2 == 0 and back == pat)
st, _, _ = write10(lba, orig)
st2, _, back = read10(lba, 128)
check('restaurar lo que habia', st == 0 and back == orig)

t = time.time()
for k in range(8):
    st, _, d = read10(lba - 128 * (k + 1), 128)
    st2, _, _ = write10(lba - 128 * (k + 1), d)
    if st or st2: break
dt = time.time() - t
check('512 KB leer+reescribir', st == 0 and st2 == 0, f'{2 * 512 / dt:.0f} KB/s combinados')

lib.libusb_release_interface(h, 3)
print('TODO OK' if ok else 'HAY FALLOS')
