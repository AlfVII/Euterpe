"""Decodifica el resumen que el reproductor guarda en flash (0x08060000). Uso: python3 diag.py diag.bin
Mantener en sintonia con diag_t de diag.c."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
head = struct.unpack('<14I', d[:56])
(magic, sd, fat, size_mb, n_alb, n_song, dirs, scan_ms, retries, pool, flags, vbat, chg, usb) = head
if magic != 0x4C505545:
    sys.exit('sin resumen del reproductor (magic %08X)' % magic)
SD = {0: 'sin reloj de 48 MHz', 1: 'NO HAY TARJETA', 2: 'no termina de inicializar', 3: 'falla CID', 4: 'falla RCA',
      5: 'falla CSD', 6: 'falla seleccion', 7: 'falla lectura 1 bit', 8: 'falla paso a 4 bits', 9: 'falla lectura 4 bits', 100: 'OK'}
FAT = {0: 'FAT32 OK', 1: 'error de lectura', 2: 'sin sistema de archivos reconocible', 3: 'exFAT (hay que formatear en FAT32)',
       4: 'FAT16 (no soportado)'}
s = lambda b: b.split(b'\0')[0].decode('utf-8', 'replace')
print('microSD   :', SD.get(sd, sd), '| %.1f GB' % (size_mb / 1024) if sd == 100 else '')
if sd == 100:
    print('Archivos  :', FAT.get(fat, fat))
if sd == 100 and fat == 0:
    print('Biblioteca: %d albumes, %d canciones, %d carpetas, %.1f s, %d reintentos de lectura, textos %d bytes%s%s' % (
        n_alb, n_song, dirs, scan_ms / 1000, retries, pool, ' | DEMASIADAS (limite)' if flags & 1 else '',
        ' | SIN SITIO PARA TEXTOS' if flags & 2 else ''))
print('Bateria   : %.2f V | %s | %s' % (vbat / 1000, 'cargando' if chg else 'no carga', 'USB enchufado' if usb else 'sin USB'))
o = 56
for i in range(6):
    t, a, n = struct.unpack('<40s28sI', d[o:o + 72]); o += 72
    if t[0]:
        print('  album %d: "%s" - %s (%d canciones)' % (i, s(t), s(a) or '?', n))
for i in range(8):
    t, dur, al = struct.unpack('<44sII', d[o:o + 52]); o += 52
    if t[0]:
        print('  cancion %d: "%s" %d:%02d (album %d)' % (i, s(t), dur // 60, dur % 60, al))
if len(d) >= o + 16:
    wd, fl, pc, lr = struct.unpack('<4I', d[o:o + 16])
    if wd != 0xFFFFFFFF:
        print('Reinicio  :', 'POR FALLO GRAVE en PC=%08X LR=%08X (arm-none-eabi-addr2line -e player.elf %08X)' % (pc, lr, pc)
              if fl else 'POR WATCHDOG (programa colgado)' if wd else 'normal')
