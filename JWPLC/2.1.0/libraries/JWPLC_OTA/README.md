# JWPLC_OTA

`JWPLC_OTA` actualiza el programa del **JWPLC Basic** por la red, por WiFi o cable, sin que nadie esté frente al equipo.

El proceso sigue trabajando mientras la versión nueva baja a la microSD. El programa decide cuándo instalarla; la
instalación tarda unos segundos, con las salidas apagadas.

## Qué hace automáticamente el JWPLC

- busca una versión nueva cada 6 horas, la descarga y comprueba que llegó entera y que es para esa placa (v2 o v3);
- guarda una copia de la versión actual antes de instalar;
- si la versión nueva no arranca, o se reinicia en sus primeros 30 segundos, vuelve sola a la anterior;
- si se corta la energía durante la instalación, la termina al volver;
- no repite sola una versión que ya falló.

## Qué necesita

- microSD puesta;
- la partición de recuperación (la opción recomendada de **Partition Scheme**), grabada con este package;
- un servidor web con los archivos: el del cliente, o una PC de la red para probar.

## Inicio rápido

```cpp
#include <JWPLC_OTA.h>
#include <JWPLC_WiFi.h>

void setup()
{
    JWPLC_WiFi.connect("MiRed", "MiClave");
    JWPLC_Red.useAuto();
    JWPLC_OTA.begin("Bombeo", "1.2.0", "https://servidor.com/bombeo/manifest-{placa}.txt");
}

void loop()
{
    const bool bomba = digitalRead(I0_0);
    digitalWrite(Q0_0, bomba);

    if (JWPLC_OTA.ready() && !bomba) // solo con la bomba parada
        JWPLC_OTA.install();
}
```

## Publicar una versión

1. Suba el número de versión en el sketch y exporte el binario (el `.bin` del programa, no el `.merged.bin`).
2. Arme la carpeta:

   ```text
   node tools/ota/publicar.mjs --bin Bombeo.ino.bin --program Bombeo --version 1.3.0 --out salida
   ```

3. Copie al servidor primero el `.bin` y al final `manifest-v2.txt` o `manifest-v3.txt`.

Para probar en la red local: `node tools/ota/publicar.mjs --servir salida` y la dirección
`http://<IP de la PC>:8080/manifest-{placa}.txt`.

## Seguridad

- `https://` verifica el certificado con las raíces de Let's Encrypt. Con otra CA: `setCACert(pem)`.
- `http://` sin cifrar solo se acepta con una IP de la red local.
- **Firma (recomendada):** `publicar.mjs --claves carpeta` crea el par de claves, `--key ota_privada.pem` firma y
  `setPublicKey(pem)` hace que el equipo rechace todo lo que no lleve esa firma, aunque alguien entre al servidor.
- `setToken("...")` manda `Authorization: Bearer` solo al servidor del manifiesto.

## Funciones

| Función | Qué hace |
|---|---|
| `begin(programa, version, direccion)` | Empieza a buscar. `{placa}` se cambia por `v2` o `v3` |
| `available()` / `ready()` | Hay versión nueva / ya está descargada y comprobada |
| `install()` | Reinicia e instala. Si devuelve `false`, no se pudo |
| `check()` / `download()` | Buscar o descargar ahora, sin esperar |
| `progress()`, `statusString()`, `errorString()` | Para mostrar en la pantalla |
| `newVersion()`, `notes()` | Versión encontrada y sus notas |
| `lastInstall()`, `lastInstallVersion()` | `OTA_INSTALL_OK`, `OTA_INSTALL_ROLLED_BACK`, `OTA_INSTALL_FAILED`... |
| `setInterval(minutos)`, `setAutoDownload(bool)` | Cada cuánto busca; si descarga sola |

En JWPLC IDE la búsqueda y la descarga son reales; `install()` solo deja el pedido hecho y la firma no se comprueba.
