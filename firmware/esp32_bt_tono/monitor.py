"""Muestra lo que imprime el ESP32 por el puente USB del STM32 (sin resetearlo). Uso: python3 monitor.py [segundos]"""
import serial, sys, time
s = serial.Serial(); s.port = '/dev/ttyACM0'; s.baudrate = 115200; s.timeout = 0.5
s.dtr = False; s.rts = False                     # EN e IO0 sueltos: el ESP32 sigue a lo suyo
s.open()
end = time.time() + (float(sys.argv[1]) if len(sys.argv) > 1 else 1e9)
while time.time() < end:
    line = s.readline()
    if line:
        sys.stdout.write(line.decode('utf-8', 'replace')); sys.stdout.flush()
