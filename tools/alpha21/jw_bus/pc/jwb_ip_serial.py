import serial,sys,time,re
# Lee el monitor serie del maestro sin reiniciarlo, guarda el log y escribe la IP cuando aparece «JWB_FULL listo IP=».
# Uso: jwb_ip_serial.py <puerto> <log> <segundos> [corta]
p=serial.Serial(); p.port=sys.argv[1]; p.baudrate=115200; p.dtr=False; p.rts=False; p.timeout=0.5; p.open()
out=open(sys.argv[2],'a',encoding='utf-8'); end=time.time()+float(sys.argv[3]); ip=None
while time.time()<end:
    l=p.readline().decode(errors='replace')
    if l: out.write(l); out.flush()
    m=re.search(r'JWB_FULL listo IP=([0-9.]+)',l)
    if m and not ip: ip=m.group(1); print(ip,flush=True)
    if ip and len(sys.argv)>4: break
