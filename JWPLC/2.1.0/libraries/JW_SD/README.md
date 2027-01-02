# JW_SD

`JW_SD` es una librería para microSD basada en la librería nativa `SD`, pensada para trabajar de forma más segura en proyectos Arduino/ESP32 con **bus SPI compartido**.

Fue creada para el ecosistema **JWPLC**, pero también puede usarse en proyectos Arduino/ESP32 normales.

En `JWPLC Basic`, la microSD comparte SPI con:

- TFT ST7789.
- Ethernet W5500.
- FRAM SPI.
- microSD.

Por eso `JW_SD` agrega una capa de protección para operaciones comunes de archivo y ayuda a evitar accesos simultáneos al bus.

---

## Objetivo

Permitir un uso limpio:

```cpp
auto file = sd.open("/log.txt", FILE_APPEND);

if (file)
{
    file.println("Hola JWPLC");
    file.close();
}
```

sin que el usuario tenga que recordar manualmente `lock()` / `unlock()` en operaciones comunes de archivo.

---

## Cuándo usar `JW_SD`

Usa `JW_SD` cuando:

- tu proyecto comparte el bus SPI con otros periféricos;
- necesitas leer o escribir archivos desde Arduino;
- quieres una API sencilla encima de `SD`;
- quieres proteger operaciones comunes usando callbacks de bloqueo;
- trabajas con logs, recetas, configuraciones o archivos para HMI.

En proyectos muy simples con una sola microSD en SPI, también podrías usar directamente `SD`, pero en JWPLC Basic se recomienda `JW_SD`.

---

## Clases principales

| Clase | Uso |
|---|---|
| `JW_SD` | Objeto principal para inicializar y manejar la microSD. |
| `JWPLCFile` | Wrapper de archivo protegido. |
| `File` | Acceso nativo opcional mediante `openNative()`. |

---

## Instalación

### Como librería externa

1. Copia la librería en tu carpeta de librerías de Arduino.
2. Reinicia Arduino IDE.
3. Incluye:

```cpp
#include <JW_SD.h>
```

### Dentro del package JWPLC

En `JWPLC Basic`, normalmente se usa mediante el objeto global:

```cpp
JWPLC_SD
```

En ese caso, el package puede exponer la microSD ya integrada al runtime y al bus SPI compartido. No hace falta `#include <JW_SD.h>`: el package ya la carga.

---

## Uso básico standalone

```cpp
#include <Arduino.h>
#include <JW_SD.h>

JW_SD sd;

void setup()
{
    Serial.begin(115200);
    delay(1000);

    if (!sd.begin(JWPLC_SD_CS))   // GPIO32 en el JWPLC Basic
    {
        Serial.println("No se pudo iniciar la SD");
        return;
    }

    auto file = sd.open("/log.txt", FILE_APPEND);

    if (file)
    {
        file.println("Hola desde JW_SD");
        file.close();
    }
}

void loop()
{
}
```

---

## Uso con tipo explícito

```cpp
JWPLCFile file = sd.open("/log.txt", FILE_APPEND);
```

## Uso con `auto`

```cpp
auto file = sd.open("/log.txt", FILE_APPEND);
```

Ambas formas son equivalentes.

---

## Ejemplo: escribir un log

```cpp
#include <Arduino.h>
#include <JW_SD.h>

JW_SD sd;

void setup()
{
    Serial.begin(115200);
    delay(1000);

    if (!sd.begin(JWPLC_SD_CS))   // GPIO32 en el JWPLC Basic
    {
        Serial.println("SD no disponible");
        return;
    }

    auto file = sd.open("/events.csv", FILE_APPEND);

    if (!file)
    {
        Serial.println("No se pudo abrir /events.csv");
        return;
    }

    file.println("time_ms,event,value");
    file.print(millis());
    file.print(",boot,");
    file.println(1);
    file.close();

    Serial.println("Log escrito");
}

void loop()
{
}
```

---

## Ejemplo: leer un archivo

```cpp
#include <Arduino.h>
#include <JW_SD.h>

JW_SD sd;

void setup()
{
    Serial.begin(115200);
    delay(1000);

    if (!sd.begin(JWPLC_SD_CS))   // GPIO32 en el JWPLC Basic
    {
        Serial.println("SD no disponible");
        return;
    }

    auto file = sd.open("/config.txt", FILE_READ);

    if (!file)
    {
        Serial.println("No existe /config.txt");
        return;
    }

    while (file.available())
    {
        Serial.write(file.read());
    }

    file.close();
}

void loop()
{
}
```

---

## Ejemplo: listar archivos

```cpp
#include <Arduino.h>
#include <JW_SD.h>

JW_SD sd;

void listDir(const char *dirname)
{
    File root = sd.openNative(dirname, FILE_READ);

    if (!root)
    {
        Serial.println("No se pudo abrir directorio");
        return;
    }

    if (!root.isDirectory())
    {
        Serial.println("No es directorio");
        root.close();
        return;
    }

    File file = root.openNextFile();

    while (file)
    {
        Serial.print(file.isDirectory() ? "[DIR] " : "[FILE] ");
        Serial.print(file.name());

        if (!file.isDirectory())
        {
            Serial.print(" | ");
            Serial.print(file.size());
            Serial.print(" bytes");
        }

        Serial.println();

        file.close();
        file = root.openNextFile();
    }

    root.close();
}

void setup()
{
    Serial.begin(115200);
    delay(1000);

    if (!sd.begin(JWPLC_SD_CS))   // GPIO32 en el JWPLC Basic
    {
        Serial.println("SD no disponible");
        return;
    }

    listDir("/");
}

void loop()
{
}
```

> Nota: para operaciones avanzadas como recorrer directorios, `openNative()` puede ser práctico, pero sus operaciones posteriores ya no quedan protegidas automáticamente por `JWPLCFile`.

---

## Bus SPI compartido

Para proyectos con varios periféricos SPI, se pueden configurar callbacks:

```cpp
sd.setBusLockCallbacks(lockCallback, unlockCallback, userData, 100);
```

Cada operación de `JWPLCFile` intenta bloquear el bus antes de ejecutar la operación sobre el `File` nativo.

Patrón recomendado:

1. Abrir archivo con `open()`.
2. Escribir/leer.
3. Cerrar archivo.
4. Evitar mantener archivos abiertos más tiempo del necesario.

---

## `open()` vs `openNative()`

### `open()`

```cpp
auto file = sd.open("/log.txt", FILE_APPEND);
```

Devuelve un `JWPLCFile`.

Ventajas:

- operaciones comunes protegidas;
- mejor para bus SPI compartido;
- recomendado para uso normal.

### `openNative()`

```cpp
File file = sd.openNative("/log.txt", FILE_READ);
```

Devuelve un `File` nativo de Arduino.

Ventajas:

- compatibilidad con APIs avanzadas;
- útil para directorios y funciones no envueltas por `JWPLCFile`.

Advertencia:

- las operaciones posteriores como `println()`, `read()` o `close()` ya no quedan protegidas automáticamente por `JW_SD`.

---

## Guardar sin detener `loop()` — alpha.22

Se usan las funciones de siempre:

```cpp
JWPLCFile archivo = JWPLC_SD.open("/produccion.csv", FILE_APPEND);
archivo.println("lote 15,ok");
archivo.close();
```

En el JWPLC Basic, `open()`, `print()`, `write()` y `close()` llamados desde `loop()` dejan los datos en RAM y vuelven
enseguida; el package los graba en la tarjeta por detrás. En la v3 también dentro de `setup()`; en la v2, `setup()`
graba directo.

- `flush()` espera hasta que los datos estén grabados. Úsalo si tu programa necesita esa confirmación:
  `archivo.getWriteError()` es distinto de 0 si no se pudieron grabar.
- `JWPLC_SD.writesPending()` dice si aún falta grabar algo y `JWPLC_SD.failedWrites()` cuenta los archivos que no se
  pudieron grabar desde el arranque. Sin tarjeta, `open()` falla como siempre.
- Si se corta la energía antes de grabar, se pierde lo que estaba en RAM. Con `ESP.restart()` o una OTA, primero se graba.
- Al abrir un archivo para leer, o al usar `exists()`, `remove()` o `rename()`, primero se graba lo pendiente.
- Si la carpeta no existe, se crea.
- En RAM caben 256 KB por archivo en la v3 y 4 KB en la v2. Si no caben, `write()` espera a la tarjeta.
- Hasta 4 archivos a la vez se guardan así. Desde otras tareas, o con un objeto `JW_SD` propio, se guarda directo.

Leer con `open()` y `read()` espera a la tarjeta en esa línea: unos 3,5 ms para 1 KB y 9 ms para 16 KB en la v3. Mientras
espera siguen las entradas, la pantalla y las comunicaciones internas.

## Archivos muy grandes: `JWPLCFileJob` — alpha.22

Opcional. Para leer un archivo grande sin que `loop()` espere, `JWPLCFileJob` deja el pedido y avisa cuando terminó.
También guarda y reemplaza un archivo completo de forma más segura ante un corte.

```cpp
JWPLCFileJob receta;

void setup()
{
    receta.read(JWPLC_SD, "/receta.txt");
}

void loop()
{
    if (receta.done())          // una sola vez, al terminar
    {
        if (receta.ok())
            Serial.println(receta.text());
        else
            Serial.println(receta.errorString());
    }
}
```

| Función | Qué hace |
|---|---|
| `read(JWPLC_SD, ruta)` | Pide leer el archivo completo. |
| `write(JWPLC_SD, ruta, texto)` | Pide reemplazar el archivo. También acepta un arreglo de bytes y su tamaño. |
| `writeFrom(JWPLC_SD, ruta, arreglo, tamaño)` | Igual que `write()`, pero sin copiar el arreglo. |
| `append(JWPLC_SD, ruta, texto)` | Pide agregar al final. |
| `busy()` | `true` mientras el pedido está pendiente o en curso. |
| `done()` | `true` una sola vez, cuando termina bien o mal. |
| `ok()`, `error()`, `errorString()` | Resultado del último pedido. |
| `size()`, `transferred()` | Tamaño y avance en bytes. |
| `text()`, `byteAt(i)`, `copyTo(arreglo, tamaño)` | Contenido leído. |
| `clear()` | Libera la memoria del contenido leído. |

Reglas:

- `read()`, `write()` y `append()` devuelven `false` si el pedido no se aceptó: sin tarjeta, sin memoria o con otro pedido
  del mismo objeto en curso.
- El contenido se copia al pedir, así que puedes cambiar tu variable enseguida. El archivo completo ocupa RAM: en la v3 va a
  la PSRAM; en la v2 conviene no pasar de unos 32 KB.
- Copiar un arreglo grande también detiene `loop()`: en la v3, unos 0,1 ms por cada KB que va de PSRAM a PSRAM (256 KB, unos
  27 ms). Para archivos grandes usa `writeFrom()`, que no copia y detiene `loop()` menos de 1 ms: no cambies el arreglo hasta que
  `done()` avise.
- `write()` y `writeFrom()` escriben en `<ruta>.tmp` y al final reemplazan el archivo. Si se corta la energía mientras escribe, queda el
  archivo anterior. Entre borrar el anterior y renombrar hay un instante en que solo existe el `.tmp`.
- Varios objetos se atienden en el orden en que pidieron.
- Mientras hay un pedido en curso, `JWPLC_SD.open()` o `exists()` desde `loop()` pueden esperar a que termine una parte.

Ejemplo: `JWPLC_GlobalPeripherals/09.microSD_Sin_Detener_Loop`.

---

## Registro automático: configurar una vez y olvidarse

```cpp
JWPLCDataLog registro;
float temperatura = 24.0;   // las variables registradas son globales

void setup()
{
    registro.begin(JWPLC_SD, "/proceso.csv");
    registro.addColumn("Temp", temperatura, 1);   // 1 decimal
    registro.addPin("Bomba", Q0_0);
    registro.start(1000);                         // un registro cada 1000 ms
}
```

```text
Fecha,Hora,Temp,Bomba
2026-12-30,10:15:00,24.5,1
2026-12-30,10:15:01,24.6,1
```

- `addColumn()` acepta `bool`, enteros de hasta 32 bits y `float`; hasta 16 columnas. Periodo mínimo: 10 ms.
- `loop()` no llama a nada ni espera a la tarjeta. Un atraso no corre los registros siguientes.
- La fecha y la hora salen del RTC. Si no tiene hora: `SIN HORA` y el tiempo desde el encendido.
- FAT32 admite hasta 4 GB por archivo. Antes de llegar, el registro sigue solo en `nombre_2.csv`, `nombre_3.csv`…, sin partir
  líneas y con su encabezado.
- `stop()` detiene, `start()` sigue en el mismo archivo, `isRunning()` informa y `lostRecords()` cuenta los que no se guardaron.
- Sin tarjeta, los registros esperan en RAM (4 KB de fábrica) y se graban al volver a ponerla.
- Si se corta la energía se pierde como mucho cerca del último segundo. Con `ESP.restart()` o una OTA, primero se graba.

Ejemplo: `JWPLC_GlobalPeripherals/10.DataLog_Automatico`.

## DataLog con líneas propias

Sin más parámetros, `begin(JWPLC_SD, "/archivo.csv")` graba al juntar 512 bytes o al cumplir 1 segundo.

Es un logger de alto nivel diseñado para no escribir cada registro
directamente sobre la microSD desde el camino caliente de la aplicación.

Clase:

```cpp
JWPLCDataLog
```

Ejemplo:

```cpp
JWPLCDataLog logProceso;

void setup()
{
    logProceso.begin(
        JWPLC_SD,
        "/proceso.csv",
        4096,   // buffer RAM
        1024,   // commit threshold
        1000);  // commit timeout ms

    logProceso.writeLine("time_ms,temp,state");
}

void loop()
{
    char line[64];

    snprintf(
        line,
        sizeof(line),
        "%lu,%.1f,%u",
        millis(),
        42.5f,
        1u);

    logProceso.writeLine(line);

    // En JWPLC Basic normal no es obligatorio llamar service()
    // continuamente: el runtime atiende el manager de DataLogs.
}
```

El buffer se reserva al ejecutar `begin()`. Cada objeto representa un archivo
independiente.

APIs principales:

```cpp
begin(...)
write(...)
writeLine(...)
service()
commit()
close()

isActive()
path()
bufferSize()
pendingBytes()
freeBytes()
commitThreshold()
commitTimeout()

acceptedWrites()
acceptedBytes()
committedBytes()
commitCount()
failedCommits()

lastError()
lastErrorString()
status()
```

El manager de `JW_SD` admite actualmente:

```text
MAX_DATALOGS=4
```

Diagnóstico global:

```cpp
JWPLC_SD.serviceDataLogs();
JWPLC_SD.activeDataLogs();
```

### Autoservicio en JWPLC Basic

El core expone un callback de DataLog y el `jwplcSystemTask` llama
periódicamente al manager.

Por tanto:

```text
DATALOG_BUFFERED_API=PRODUCT
DATALOG_SYSTEM_AUTOSERVICE=YES
```

`service()` sigue disponible para uso explícito/standalone.

### Reglas de uso

- `write()/writeLine()` aceptan datos en RAM antes del commit físico;
- el commit ocurre por threshold/timeout o llamada explícita;
- revisar `failedCommits()` / `lastError()` en aplicaciones críticas;
- `close(true)` intenta confirmar datos pendientes;
- no asumir que un dato aceptado en RAM ya fue persistido físicamente.

La regresión full-runtime Alpha12 validó DataLog con:

```text
SD_DATALOG_FAILED_COMMITS=0
```

durante las campañas de coexistencia cerradas.

---

## Recomendaciones para microSD

Para JWPLC Basic se recomienda:

- Formato **FAT32**.
- Para tarjetas grandes, usar partición **MBR**.
- exFAT no se lee. Las tarjetas de 64 GB o más vienen así: en la v3 se formatean en CONFIG.
- Cerrar archivos después de escribir.
- No retirar la microSD durante escritura.
- Evitar operaciones SD pesadas dentro de callbacks gráficos.
- Cachear datos en `loop()` y dibujar en pantalla solo variables simples.

---

## Si la tarjeta falla — alpha.22

Con una tarjeta puesta que no monta, el equipo prueba 4 veces, cada 500 ms, y después no insiste. Vuelve a probar al sacarla y
ponerla, al reiniciar o con **CONFIG > DIAGNOSTICO > TARJETA MICROSD > PROBAR OTRA VEZ**. La causa se turna en la pantalla
inicial con la IP (v3) o la fecha (v2):

| Texto | Qué pasa | Qué hacer |
|---|---|---|
| NO RESPONDE | No contesta | Volver a ponerla; si sigue, cambiarla |
| ERROR LECTURA | Contesta, pero los datos llegan mal | Limpiar contactos; si sigue, cambiarla |
| FORMATO EXFAT, FORMATO NTFS, OTRO FORMATO | El equipo solo usa FAT32 | Formatearla en FAT32 |
| SIN FORMATO | No tiene ningún formato conocido | Formatearla en FAT32 |
| FAT DAÑADA | Es FAT, pero con la estructura dañada | Copiar los datos en una PC, si se puede, y formatearla |
| NO MONTA | Otra causa | Probar otra tarjeta |
| LLENA | Funciona, pero no queda espacio | Borrar archivos |
| NO GRABA | Se lee, pero rechaza lo que se graba | Cambiarla |

El programa también puede saberlo:

```cpp
if (JWPLC_SD.fault() != JW_SD_FAULT_NONE) { Serial.println(JWPLC_SD.faultText()); }
```

---

## Formatear en FAT32 desde el equipo (v3) — alpha.22

**No es una función del programa.** Formatear borra la tarjeta, así que solo se hace en la pantalla del equipo:
**CONFIG > DIAGNOSTICO > TARJETA MICROSD > FORMATEAR TARJETA**. Pide el PIN de administrador y una
confirmación que empieza en CANCELAR.

- La opción solo aparece con una tarjeta que el equipo no puede leer (otro formato, sin formato o FAT dañada). Una FAT32 que
  funciona no se puede borrar desde ahí.
- El programa sigue. Mientras formatea, `isReady()` es `false` y abrir o leer falla enseguida.
- El sketch puede saber si hace falta, por ejemplo para avisar en su pantalla:

```cpp
if (JWPLC_SD.needsFormat()) { /* hay tarjeta, pero no un FAT32 sano: formatearla en CONFIG */ }
```

- `needsFormat()` es `false` si la tarjeta falla al leer: así no se sugiere borrar una tarjeta con datos por un mal contacto.

---

## Problemas comunes

### La SD no inicia

Revisar:

- Pin CS correcto.
- Alimentación estable.
- Tarjeta formateada en FAT32.
- Partición MBR en tarjetas grandes.
- Cableado SPI.
- Que otro periférico SPI no esté dejando el bus bloqueado.

### Archivo no abre

Revisar:

- Ruta con `/` inicial.
- Modo correcto: `FILE_READ`, `FILE_WRITE`, `FILE_APPEND`.
- Que la tarjeta esté montada.
- Que el archivo exista si se abre solo lectura.

### Datos corruptos o archivo incompleto

Posibles causas:

- Retiro de microSD durante escritura.
- Falta de `close()`.
- Reset del equipo durante escritura.
- Acceso simultáneo al bus SPI.
- Escrituras demasiado frecuentes sin control.

### Conflictos con TFT/Ethernet/FRAM

En JWPLC Basic, evita consultar SD desde callbacks de dibujo.

Recomendado:

```cpp
// En loop()
actualizarEstadoDesdeSD();

// En callback gráfico
dibujarVariablesCacheadas();
```

No recomendado:

```cpp
// Dentro de callback gráfico
auto file = JWPLC_SD.open("/log.txt", FILE_READ);
```

---

## Correcciones de mantenimiento en Alpha13

Se corrigió un carácter de control NUL accidental en la fuente de SD y
se volvió a generar `libJW_SD.a` desde el código corregido. Se conserva
la API `JWPLC_SD` y el DataLog buffered de Alpha12.

Se comprobó en un JWPLC Basic real que la microSD puede montarse y
abrir su carpeta raíz en modo **sólo lectura**, con RTC y botonera activos.
Esa prueba no incluye escritura o extracción de la tarjeta en caliente.

**Recomendación:** cierra los archivos después de escribir y no realices
operaciones SD dentro de callbacks gráficos.

## Pines en el JWPLC Basic (2.1.0-alpha.14)

La microSD comparte el bus SPI con la TFT, el W5500 y la FRAM; cada chip se
elige con su propio pin CS. En vez de escribir el número (`32`), los ejemplos
y este README usan la constante que define el core del JWPLC:

```cpp
JW_SD sd(JWPLC_SD_CS);   // o sd.begin(JWPLC_SD_CS)
```

Así el sketch sigue siendo correcto aunque cambie la placa, y se evita
confundir el CS de la microSD con el de otro periférico del bus.

En un sketch normal del JWPLC Basic no necesitas crear un `JW_SD` propio:
usa el objeto global `JWPLC_SD`, que el runtime ya inicializa. Los ejemplos
standalone de esta librería crean su propia instancia para poder usarse
también fuera del package.

La librería y su `libJW_SD.a` no cambian en esta versión.

## Estado Alpha12 (funcionalidad conservada en Alpha13 y 2.1.0-alpha.14)

```text
JWPLC ESP32 v2.1.0-alpha.14 (funcionalidad de v2.1.0-alpha.12)
JW_SD 1.0.2
SPI_SHARED_BUS_PROTECTION=YES
DATALOG_BUFFERED_API=YES
DATALOG_SYSTEM_AUTOSERVICE=YES
FULL_RUNTIME_DATALOG=PASS_PHYSICAL
```

La documentación futura de otros ciclos debe mantenerse fuera de este README
de cierre cuando todavía no corresponda al package publicado.

## Ejemplos

En Arduino IDE: *Archivo → Ejemplos → JW_SD*. Todos imprimen en el Monitor serie a 115200 y corren también en JWPLC Sim.

- `BasicReadWrite`: añade una línea a un archivo de la microSD y lo lee completo.
- `CardInfo`: tipo y tamaño de la tarjeta.
