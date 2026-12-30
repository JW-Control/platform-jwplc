# midi_a_buzzer.py

Convierte un archivo MIDI en hasta 4 voces para `JWPLC_Buzzer.play(v1, v2, v3, v4)` (A22.14).
Solo necesita Python 3, sin librerías extra. No es parte del package.

```powershell
cd C:\Users\jeykc\Documentos\GitHub\platform-jwplc\tools\buzzer
python midi_a_buzzer.py C:\ruta\de\tu\cancion.mid --pistas          # ver pistas y canales
python midi_a_buzzer.py C:\ruta\de\tu\cancion.mid --sketch --wav    # .h + carpeta con .ino + vista previa
```

Reparto: una nota que ya suena se queda en su voz hasta terminar (no se corta ni se repite). Las nuevas: voz 1 = melodía (la nota más aguda, o la de `--melodia <pista>`), voz 2 = la más grave,
voces 3 y 4 = las demás por fuerza. La batería (canal 10) se ignora.

| Opción | Para qué |
|---|---|
| `--melodia 2` / `--canal-melodia 1` | La melodía sale de esa pista o canal (si no, la nota más aguda). |
| `--quitar 4,5` / `--quitar-canal 3` | Ignorar pistas o canales (acompañamientos que estorban). |
| `--transponer 12` | Subir una octava (el buzzer casi no suena bajo 150–200 Hz). |
| `--subir-graves 180` | Solo las notas por debajo de 180 Hz suben de octava (bajos que el buzzer no suena). |
| `--vel-min 40` | Ignora notas suaves (útil con MIDIs sacados de un MP3). |
| `--desde 10 --hasta 40` | Recortar (segundos). |
| `--velocidad 120` | Más rápido (%). |
| `--recortar-solapes 100` | En una misma pista, corta la nota anterior si la siguiente empieza hasta 100 ms antes (solapes de editar a mano). |
| `--rejilla 10` | Ms a los que se redondean los tiempos. |
| `--nombre La_Medalla` | Nombre de los arreglos y del sketch. |

Cada nota ocupa 4 bytes de flash; una canción de 3 minutos a 4 voces suele quedar en unos pocos KB.
