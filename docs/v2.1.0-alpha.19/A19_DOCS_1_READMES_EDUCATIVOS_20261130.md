# A19 DOCS 1 · READMEs educativos de las librerías (30/11/2026)

```text
A19_DOCS_1_READMES_NUEVAS=PASS
A19_DOCS_1_READMES_ANTIGUAS=PASS
A19_DOCS_1_SNIPPETS_COMPILADOS=PENDING
```

Rama `v2.1.0-alpha.19/JWPLC-Sim/feature/readmes-educativos` (desde `…/main` = bb9ffa1).

## Formato común

Mismo esquema que `JWPLC_ModbusTCP`, `JWPLC_Ethernet` y `JWPLC_Display`:

1. Qué es (dos párrafos) · 2. ¿Para qué sirve? · 3. Qué hace automáticamente el JWPLC · 4. Inicio rápido ·
5. Conceptos básicos · 6. Ejemplos del package · 7. Ejemplo 1 Básico / 2 Intermedio / 3 Aplicación real /
4 Avanzado de usuario · 8. API de usuario (por nivel) · 9. Errores comunes · 10. API avanzada (si aplica) ·
11. Compatibilidad · 12. Versión.

Regla 9 de `CLAUDE.md`: todo el código de usuario de los README usa solo «.» (sin `::`, `*` ni `&`).

## Librerías reescritas (alpha.19 y alpha.16)

| Librería | Versión | Antes |
|---|---|---|
| `JWPLC_WiFi` | 0.1.0 | tabla de API |
| `JWPLC_Red` | 0.1.0 | tabla de API |
| `JWPLC_TLS` | 0.1.0 | tabla de API |
| `JWPLC_NTP` | 0.1.0 | tabla de API |
| `JWPLC_MQTT` | 0.1.0 | tabla de API |
| `JWPLC_HTTP` | 0.1.0 | tabla de API |
| `JWPLC_MDNS` | 0.1.0 | tabla de API |
| `JWPLC_Cloud` | 0.1.0 | notas |
| `JWPLC_Web` | 0.1.0 | notas y seguridad (se conserva todo) |
| `JWPLC_Expansion` | 0.1.0 | notas |
| `JWPLC_Runtime` | 0.2.0 | notas (se agrega la lista de bloques del editor FBD) |
| `JWPLC_UI_Widgets` | 0.5.0 | tabla de widgets |

## Librerías antiguas (ya tenían el formato)

`JWPLC_Display`, `JWPLC_Ethernet`, `JWPLC_GlobalPeripherals`, `JWPLC_ModbusRTU`, `JWPLC_RS485` y `JWPLC_TFT`:
se agrega la sección «Ejemplos del package» con los ejemplos actuales. Las siete (con `JWPLC_ModbusTCP`) pasan
la sección «Versión» a 2.1.0-alpha.19. No se tocan los `JW_*` (librerías base) ni las del core ESP32.

## Evidencia

- `[visto]` cada llamada de los README existe en `src/*.h` de su librería; límites, textos de estado y
  rangos (`setInterval`, `setTimeout`, `setMaxResponse`, `validName`, `addVar`) revisados en los `.cpp`.
- `[visto]` los Ejemplos 1–4 se basan en los sketches del package de cada librería (se citan por nombre);
  los fragmentos propios del README son cortos y no se compilaron aparte.
- `[no verificado]` compilación de los fragmentos nuevos del README (no son sketches del package).

## Notas para el cierre

- `JWPLC_UI_Widgets.h` define `JWPLC_UI_WIDGETS_VERSION "0.3.0"` y el comentario de cabecera dice 0.3.0,
  pero `library.properties` dice 0.5.0. El README sigue a `library.properties`.
- `JWPLC_UITrend.querySDHistory(..., float *outBuffer, ...)` pide un puntero al usuario (contra la regla 9);
  no se documenta en el README.
