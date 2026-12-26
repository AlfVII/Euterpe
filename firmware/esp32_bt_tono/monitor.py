"""Muestra lo que imprime el ESP32 por el puente USB del STM32 (sin resetearlo). Uso: python3 monitor.py [segundos]"""
import serial, sys, time
s = serial.Serial(); s.port = '/dev/ttyACM0'; s.baudrate = 115200; s.timeout = 0.5
# Linux abre el puerto con DTR y RTS a 1 y el puente del STM32 pone EN a 0 (reset del ESP32) con RTS=1 y DTR=0:
# hay que bajar primero RTS y despues DTR. pyserial al abrir toca primero DTR, asi que se abre con DTR a 1.
s.dtr = True; s.rts = False
s.open()
s.dtr = False                                    # EN e IO0 sueltos: el ESP32 sigue a lo suyo
end = time.time() + (float(sys.argv[1]) if len(sys.argv) > 1 else 1e9)
while time.time() < end:
    line = s.readline()
    if line:
        sys.stdout.write(line.decode('utf-8', 'replace')); sys.stdout.flush()
