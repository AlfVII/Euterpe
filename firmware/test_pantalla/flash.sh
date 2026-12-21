#!/bin/bash
# Graba test.bin sin tocar botones: si corre el firmware de prueba (USB 1209:0001, DFU runtime) le manda
# DFU_DETACH y espera al cargador de la ROM (0483:df11). Si la placa ya esta en el cargador, graba directamente.
# Desde WSL hace falta usbipd (attach --auto-attach) para que la placa llegue a Linux en los dos modos.
set -e
BIN=${1:-test.bin}
have() { lsusb | grep -qi "$1"; }
if ! have 0483:df11; then
    if have 1209:0001; then
        echo "firmware en marcha: pidiendo el cargador DFU..."
        dfu-util -d 1209:0001 -e >/dev/null 2>&1 || true
    else
        echo "no veo la placa (ni 1209:0001 ni 0483:df11). Enchufala; si no arranca el USB: mantener VOL- al enchufar." >&2
    fi
    for i in $(seq 1 60); do have 0483:df11 && break; sleep 0.5; done
    have 0483:df11 || { echo "el cargador DFU no aparecio en 30 s" >&2; exit 1; }
    sleep 1
fi
dfu-util -a 0 -d 0483:df11 -s 0x08000000:leave -D "$BIN" 2>&1 | grep -v "^\(Download\|Erase\)\s*\[" 
