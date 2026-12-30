Programas de prueba ya compilados, para grabar en las placas del banco sin compilar en la laptop. Rama temporal: se borra al cerrar las pruebas.
v3: esptool --chip esp32s3 --port COMx --baud 921600 write-flash -z 0x0 X.ino.bootloader.bin 0x8000 X.ino.partitions.bin 0xe000 boot_app0.bin 0x10000 X.ino.bin
v2: igual, con --chip esp32 y el bootloader en 0x1000.
