"""Decodifica el informe que el firmware de prueba guarda en flash (0x08060000)."""
import struct, sys
d = open(sys.argv[1], 'rb').read()
f = struct.unpack('<5I4s14I9I8s2I', d[:132])
names = ['magic', 'hse_ok', 'sysclk', 'lcd_id', 'tp_addr', 'tp_pid', 'tp_cfg_ver', 'tp_xres', 'tp_yres', 'touches',
         'touch_x', 'touch_y', 'tp_i2c_err', 'pins', 'vbat_mv', 'n_volup', 'n_voldn', 'n_btn', 'uptime_ms', 'saves',
         'lse_ms', 'esp_state', 'esp_rom_bytes', 'esp_mac_hi', 'esp_mac_lo', 'esp_boot_bytes', 'sd_stage', 'sd_mb', 'sd_mid',
         'sd_pnm', 'sd_sig', 'sd_hc']
r = dict(zip(names, f))
if r['magic'] != 0x31545545:
    sys.exit('sin informe (magic %08X): el firmware no llego a guardarlo' % r['magic'])
p = r['pins']
print('HSE 12 MHz / PLL :', 'OK' if r['hse_ok'] else 'FALLA', '(SYSCLK %d MHz)' % (r['sysclk'] // 1000000))
print('LCD ID           : %06X' % r['lcd_id'], '(ST7789V = 858552)' if r['lcd_id'] == 0x858552 else '(esperado 858552)')
print('Tactil           :', ('@%02X "%s" config v%d, %dx%d' % (r['tp_addr'], r['tp_pid'].rstrip(b'\0').decode('ascii', 'replace'),
      r['tp_cfg_ver'], r['tp_xres'], r['tp_yres'])) if r['tp_addr'] else 'NO RESPONDE', '| errores I2C', r['tp_i2c_err'])
print('Toques           :', r['touches'], 'ultimo', (r['touch_x'], r['touch_y']))
print('USB / PGOOD / CHG:', 'VBUS' if p & 1 else 'sin VBUS', '| PGOOD', 'si' if not p & 4 else 'no', '| cargando', 'si' if not p & 2 else 'no')
print('Bateria          : %.2f V' % (r['vbat_mv'] / 1000))
print('Pulsaciones      : VOL+ %d  VOL- %d  ON %d' % (r['n_volup'], r['n_voldn'], r['n_btn']))
print('Tiempo / guardado: %.1f s, %d veces' % (r['uptime_ms'] / 1000, r['saves']))
if r['lse_ms'] == 0xFFFFFFFF:
    sys.exit('(informe de un firmware anterior, sin pruebas de cristal LSE, Bluetooth ni microSD)')
print('Cristal 32,768kHz:', ('OK en %d ms' % r['lse_ms']) if r['lse_ms'] else 'NO ARRANCA')
esp = {0: 'no probado', 1: 'MUDO (no envia nada por UART)', 2: 'habla (%d bytes) pero no responde a SYNC' % r['esp_rom_bytes'],
       3: 'SYNC OK, no se pudo leer la MAC', 4: 'OK'}[r['esp_state']]
print('Bluetooth ESP32  :', esp, end='')
if r['esp_state'] == 4:
    mac = (r['esp_mac_hi'] << 32) | r['esp_mac_lo']
    print('  MAC', ':'.join('%02X' % ((mac >> (8 * i)) & 0xFF) for i in range(5, -1, -1)), end='')
print('  | arranque normal: %d bytes por UART' % r['esp_boot_bytes'])
sd = {0: 'no probado (sin HSE no hay reloj de 48 MHz)', 1: 'NO HAY TARJETA (o CMD/CLK no llegan)', 2: 'la tarjeta no termina de inicializar (ACMD41)',
      3: 'falla CMD2 (CID)', 4: 'falla CMD3 (RCA)', 5: 'falla CMD9 (CSD)', 6: 'falla CMD7 (seleccion)', 7: 'falla lectura en 1 bit (D0)',
      8: 'falla paso a 4 bits (ACMD6)', 9: 'falla lectura en 4 bits (D1-D3)', 10: 'lectura 4 bits distinta de 1 bit (D1-D3)', 100: 'OK'}[r['sd_stage']]
print('microSD          :', sd, end='')
if r['sd_stage'] >= 4:
    print('  | %s %.1f GB, fabricante 0x%02X, "%s"' % ('SDHC/XC' if r['sd_hc'] else 'SDSC', r['sd_mb'] / 1024, r['sd_mid'],
          r['sd_pnm'][:5].decode('ascii', 'replace')), end='')
if r['sd_stage'] >= 8:
    print(', bloque 0 firma %04X%s' % (r['sd_sig'], ' (MBR)' if r['sd_sig'] == 0xAA55 else ''), end='')
print()
