"""Da a cada esclavo su número de equipo por el puerto serie (JWBusTest_Slave con JWB_DEV_SERIE=1).

Uso: python -I jwb_asignar.py <puerto equipo 0> <puerto equipo 1> ...
Requiere pyserial. No toca DTR/RTS para no reiniciar las placas. Termina con error si alguno no responde.
"""
import sys
import time

import serial

fallas = 0
for equipo, puerto in enumerate(sys.argv[1:]):
    ok = False
    fin = time.time() + 20
    while not ok and time.time() < fin:  # el puerto USB nativo tarda en volver tras la subida
        try:
            s = serial.Serial()
            s.port, s.baudrate, s.timeout, s.write_timeout = puerto, 115200, 0.5, 2
            s.dtr = False
            s.rts = False
            s.open()
            try:
                s.write(b"\nD%d\n" % equipo)
                limite = time.time() + 2
                while not ok and time.time() < limite:
                    ok = s.readline().decode("utf-8", "replace").strip() == "DEV=%d" % equipo
            finally:
                s.close()
        except (serial.SerialException, OSError):
            time.sleep(0.5)
    print("%s -> equipo %d %s" % (puerto, equipo, "OK" if ok else "SIN RESPUESTA"), flush=True)
    fallas += not ok
sys.exit(1 if fallas else 0)
