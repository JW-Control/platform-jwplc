# Autocompletado JWPLC en Arduino IDE: funciones que ofrece cada librería

Generado el 20/12/2026 de los headers de la rama `v2.1.0-alpha.21/JWPLC-Sim/feature/autocompletado-arduino-ide` (PR #272) con el catálogo de la extensión JWPLC Autocompletado 0.3.0 (`tools/jwplc-arduino-ide-ext/lib/catalogo.js`).

## Cómo leer esta lista

- **Orden:** el de la lista al escribir el punto (`JWPLC_ModbusRTU.`), alfabético. Al escribir letras, el IDE filtra y deja primero lo que mejor coincide.
- **Ocultas:** las de documentación «Uso interno», «Avanzado» o generadas por el HMI Designer. La extensión no las ofrece, pero clangd sí las muestra cuando termina de cargar, porque en C++ son públicas.
- **#include:** «solo» quiere decir que el core la incluye sin escribir nada. «agrega» quiere decir que, al elegir el objeto en la lista, la extensión escribe `#include <…>` en la primera línea del sketch.
- Las funciones con varias formas (sobrecargas) salen una sola vez; la columna Firma las lista todas.

## Objetos y su #include

**Sin #include (los incluye el core):** `JWPLC_Buttons`, `JWPLC_Buzzer`, `JWPLC_Display`, `JWPLC_Ethernet`, `JWPLC_FRAM`, `JWPLC_Icons`, `JWPLC_IO`, `JWPLC_ModbusRTU`, `JWPLC_RS485`, `JWPLC_RTC`, `JWPLC_SD`, `JWPLC_TFT`, `JWPLC_Time`.

**Con #include (la extensión lo agrega al elegirlos):**

- `JWPLC_Cloud` → `#include <JWPLC_Cloud.h>`
- `JWPLC_ExpansionSlave` → `#include <JWPLC_Expansion.h>`
- `JWPLC_HTTP` → `#include <JWPLC_HTTP.h>`
- `JWPLC_MDNS` → `#include <JWPLC_MDNS.h>`
- `JWPLC_ModbusTCP` → `#include <JWPLC_ModbusTCP.h>`
- `JWPLC_ModbusTCPClient` → `#include <JWPLC_ModbusTCP_Client.h>`
- `JWPLC_MQTT` → `#include <JWPLC_MQTT.h>`
- `JWPLC_NTP` → `#include <JWPLC_NTP.h>`
- `JWPLC_Red` → `#include <JWPLC_Red.h>`
- `JWPLC_Runtime` → `#include <JWPLC_Runtime.h>`
- `JWPLC_Web` → `#include <JWPLC_Web.h>`
- `JWPLC_WiFi` → `#include <JWPLC_WiFi.h>`
- Clases que se declaran en el sketch: `JW_DWIN` → `#include <JW_DWIN.h>`, `JWPLC_TLSClient` → `#include <JWPLC_TLS.h>`, `JWPLCDataLog` (sin #include), `JWPLCFile` (sin #include).

Al escribir `JW` aparecen primero los objetos y luego estas clases, en este orden: `JWPLC_Buttons`, `JWPLC_Buzzer`, `JWPLC_Cloud`, `JWPLC_Display`, `JWPLC_Ethernet`, `JWPLC_ExpansionSlave`, `JWPLC_FRAM`, `JWPLC_HTTP`, `JWPLC_Icons`, `JWPLC_IO`, `JWPLC_MDNS`, `JWPLC_ModbusRTU`, `JWPLC_ModbusTCP`, `JWPLC_ModbusTCPClient`, `JWPLC_MQTT`, `JWPLC_NTP`, `JWPLC_Red`, `JWPLC_RS485`, `JWPLC_RTC`, `JWPLC_Runtime`, `JWPLC_SD`, `JWPLC_TFT`, `JWPLC_Time`, `JWPLC_Web`, `JWPLC_WiFi`, `JW_DWIN`, `JWPLC_TLSClient`, `JWPLCDataLog`, `JWPLCFile`.

## JWPLC_Buttons (JW_MatrixButtons)

Header `JWPLC_GlobalPeripherals.h` · sin #include · 9 funciones en la lista, 16 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `applyAxis` | `bool applyAxis(uint32_t * val, uint32_t minv, uint32_t maxv, uint8_t decId, uint8_t incId, bool circularWrapOnPress = true, bool snapToStepOnRepeat = true)`<br>`bool applyAxis(uint32_t & val, uint32_t minv, uint32_t maxv, uint8_t decId, uint8_t incId, bool circularWrapOnPress = true, bool snapToStepOnRepeat = true)` | Sube o baja val entre minv y maxv con las teclas decId/incId (con repetición). true si cambió. |
| 2 | `clearPendingInput` | `void clearPendingInput()` | Descarta todo lo pendiente: pulsaciones, sueltas, repeticiones y eventos. |
| 3 | `clearPendingPresses` | `void clearPendingPresses()` | Descarta las pulsaciones pendientes de leer con pressed(). |
| 4 | `clearPendingReleases` | `void clearPendingReleases()` | Descarta las sueltas pendientes de leer con released(). |
| 5 | `clearPendingRepeats` | `void clearPendingRepeats()` | Descarta las repeticiones pendientes. |
| 6 | `isDown` | `bool isDown(uint8_t id)` | true mientras la tecla id está pulsada: BTN_LEFT, BTN_UP, BTN_RIGHT, BTN_ESC, BTN_OK o BTN_DOWN. |
| 7 | `pressed` | `bool pressed(uint8_t id)` | true una vez por cada pulsación de la tecla id (BTN_OK…): queda pendiente hasta que se lee. |
| 8 | `released` | `bool released(uint8_t id)` | true una vez cuando se suelta la tecla id: queda pendiente hasta que se lee. |
| 9 | `setRepeatEnabled` | `void setRepeatEnabled(uint8_t id, bool enabled)` | Activa o quita la repetición al mantener pulsada la tecla id (BTN_UP, BTN_DOWN…). |

Ocultas: `begin`, `beginDirect`, `clearEventQueue`, `eventCount`, `getEvent`, `setRepeatInitialDelay`, `setRepeatProfile`, `setScanDelays`, `setTaskPeriodMs`, `setVirtualDown`, `startTask`, `stopTask`, `taskPeriodMs`, `taskRunning`, `update`, `virtualDown`.

## JWPLC_Buzzer (JWPLC_BuzzerClass)

Header `JWPLC_Buzzer.h` · sin #include · 10 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `beep` | `bool beep(uint16_t durMs = 60, uint16_t freq = 2000)` | Pitido corto (2 kHz por defecto). |
| 2 | `enabled` | `bool enabled()` | true si el buzzer no está silenciado con setEnabled(false). |
| 3 | `isBusy` | `bool isBusy()` | true mientras suena una melodía o una nota (tone/beep). |
| 4 | `isPlaying` | `bool isPlaying()` | true mientras suena una melodía de play(). |
| 5 | `play` | `bool play(const JWPLC_BuzzerNote * notes, size_t count, bool loop = false, uint16_t speedPercent = 100)` | Melodía no bloqueante. notes debe seguir vivo mientras suene (const global o static). speedPercent: 100 normal, 80 más lento, 120 más rápido. Cada nota suena el 90 % de su duración y calla el 10 % restante. |
| 6 | `setEnabled` | `void setEnabled(bool enabled)` | Silencio global sin perder el volumen configurado. |
| 7 | `setVolume` | `void setVolume(uint8_t level)` | Volumen 0..255 (0 = mudo). Se puede llamar antes del primer sonido. |
| 8 | `stop` | `void stop()` | Detiene la melodía y cualquier nota. |
| 9 | `tone` | `bool tone(uint16_t freq, uint16_t durMs)` | Nota única no bloqueante. durMs = 0 suena hasta stop(). |
| 10 | `volume` | `uint8_t volume()` | Volumen actual 0..255 (0 = mudo). |

## JWPLC_Cloud (JWPLC_CloudClass)

Header `JWPLC_Cloud.h` · agrega #include · 16 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `addAlarm` | `bool addAlarm(const char [] id, const char [] text)` | Declara una alarma con su texto (hasta 60 bytes). Se activa con alarm(id, true). |
| 2 | `addBool` | `bool addBool(const char [] id, const char [] name)` | Declara una variable de sí/no (encendido/apagado). false si no cabe o el id no sirve. |
| 3 | `addNumber` | `bool addNumber(const char [] id, const char [] name, const char [] unit = "", uint8_t decimals = 1)`<br>`bool addNumber(const char [] id, const char [] name, const char [] unit, uint8_t decimals, float min, float max)` | Declara una variable numérica. id: letras, números o "_" (máx. 15); nombre hasta 40 bytes, unidad hasta 12. false si no cabe o el id no sirve. |
| 4 | `alarm` | `void alarm(const char [] id, bool active)` | Alarma activa o no. Solo cuenta el cambio: se puede llamar en cada vuelta del loop. |
| 5 | `begin` | `void begin(const char [] token)`<br>`void begin(const String & token)` | Arranca el envío a JW Cloud con el token del equipo. Se puede llamar después de declarar las variables. |
| 6 | `connectCount` | `uint32_t connectCount()` | Conexiones abiertas desde begin(). La conexión se reusa entre envíos: si crece casi como sentCount(), el servidor o la red la están cortando. |
| 7 | `end` | `void end()` | Detiene el envío a JW Cloud. |
| 8 | `isOnline` | `bool isOnline()` | true si el último envío llegó a JW Cloud. |
| 9 | `pending` | `uint16_t pending()` | Muestras guardadas que esperan red. |
| 10 | `sentCount` | `uint32_t sentCount()` | Envíos que llegaron desde begin(). |
| 11 | `set` | `void set(const char [] id, float value)`<br>`void set(const char [] id, double value)`<br>`void set(const char [] id, int value)`<br>`void set(const char [] id, unsigned int value)`<br>`void set(const char [] id, long value)`<br>`void set(const char [] id, unsigned long value)`<br>`void set(const char [] id, bool value)` | Valor actual de la variable id (no espera a la red). |
| 12 | `setInterval` | `void setInterval(uint32_t ms)` | Cada cuánto se toma y se manda una muestra (2 s a 10 min; 10 s por defecto). |
| 13 | `setProgram` | `void setProgram(const char [] name)` | Nombre del programa que se ve en JW Cloud (por ejemplo "Bombeo v1.2"). |
| 14 | `setServer` | `void setServer(const char [] host, uint16_t port = 443, bool tls = true)` | Servidor: por defecto ota.jw-control.com, puerto 443, con TLS. |
| 15 | `status` | `uint8_t status()` | Estado de la conexión como número (ver statusString()). |
| 16 | `statusString` | `const char * statusString()` | Estado de la conexión en texto, para Serial o la pantalla. |

## JWPLC_Display (JWPLC_DisplayClass)

Header `JWPLC_Display_API.h` · sin #include · 77 funciones en la lista, 5 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `busLed` | `bool busLed()` | Estado del indicador BUS. |
| 2 | `busLedAuto` | `bool busLedAuto()` | true si el indicador BUS es automático. |
| 3 | `buttonsReady` | `bool buttonsReady()` | true cuando la botonera está lista. |
| 4 | `clearEvents` | `void clearEvents()` | Borra el registro de eventos. |
| 5 | `clearFields` | `void clearFields()` | Quita todos los campos registrados. |
| 6 | `clearMenus` | `void clearMenus()` | Quita todos los menús. |
| 7 | `clearPendingInput` | `void clearPendingInput()` | Descarta las teclas pendientes de la pantalla. |
| 8 | `clearPixelMaps` | `void clearPixelMaps()` | Quita todas las imágenes registradas. |
| 9 | `clearPopups` | `void clearPopups()` | Quita todas las ventanas emergentes. |
| 10 | `dismissPopup` | `void dismissPopup(uint8_t id = JWPLC_UI_POPUP_NONE)` | Cierra la ventana emergente id (sin id, la que esté abierta). |
| 11 | `display` | `JWPLC_TFTClass & display()` | Igual que tft(): acceso a la pantalla para dibujar. |
| 12 | `enterUserUI` | `void enterUserUI()` | Pasa de la pantalla de estado (IDLE) a las páginas del usuario. |
| 13 | `errCode` | `const char * errCode()` | Código de error actual (vacío si no hay error). |
| 14 | `errLed` | `bool errLed()` | Estado del indicador ERR. |
| 15 | `ethLed` | `bool ethLed()` | Estado del indicador ETH. |
| 16 | `ethLedAuto` | `bool ethLedAuto()` | true si el indicador ETH es automático. |
| 17 | `eventCount` | `size_t eventCount()` | Cantidad de eventos registrados. |
| 18 | `fieldCount` | `size_t fieldCount()` | Cantidad de campos registrados. |
| 19 | `forceRedraw` | `void forceRedraw()` | Redibuja toda la pantalla en la próxima pasada. |
| 20 | `goIdle` | `void goIdle()` | Vuelve a la pantalla de estado (IDLE) del core. |
| 21 | `idleRefreshPeriodMs` | `uint32_t idleRefreshPeriodMs()` | Periodo de refresco de la pantalla de estado (ms). |
| 22 | `idleReturnButton` | `uint8_t idleReturnButton()` | Tecla configurada para volver a IDLE. |
| 23 | `idleReturnMode` | `IdleReturnMode idleReturnMode()` | Modo actual para volver a IDLE. |
| 24 | `idleTimeoutMs` | `uint32_t idleTimeoutMs()` | Tiempo sin teclas (ms) para volver a IDLE. |
| 25 | `idleWakeButton` | `uint8_t idleWakeButton()` | Tecla configurada para salir de IDLE. |
| 26 | `idleWakeMode` | `IdleWakeMode idleWakeMode()` | Modo actual para salir de IDLE. |
| 27 | `invalidateAllFields` | `void invalidateAllFields()` | Obliga a redibujar todos los campos. |
| 28 | `invalidateField` | `void invalidateField(uint8_t fieldId)` | Obliga a redibujar el campo fieldId. |
| 29 | `isIdleMode` | `bool isIdleMode()` | true si se ve la pantalla de estado (IDLE) del core y no la del usuario. |
| 30 | `isPixelMapVisible` | `bool isPixelMapVisible(size_t index)` | true si la imagen número index está visible. |
| 31 | `isReady` | `bool isReady()` | true cuando la pantalla ya arrancó y se puede dibujar. |
| 32 | `isUserPageSelection` | `bool isUserPageSelection()` | true mientras el usuario está eligiendo página con el selector. |
| 33 | `logEvent` | `void logEvent(uint16_t code, uint8_t transition = 1, uint8_t category = 3, uint8_t severity = 0, const char * desc = nullptr)` | Registra un evento (código, transición, categoría, severidad y descripción opcional). |
| 34 | `menuChanged` | `bool menuChanged(uint8_t menuId, uint8_t * nodeIndex = nullptr)` | true una vez por cada valor confirmado con OK en el menú menuId; menuNode() dice qué nodo fue. |
| 35 | `menuCount` | `size_t menuCount()` | Cantidad de menús registrados. |
| 36 | `menuEditing` | `bool menuEditing()` | true mientras se edita un valor de un menú. |
| 37 | `menuNode` | `uint8_t menuNode()` | Nodo del último cambio confirmado en un menú (ver menuChanged()). |
| 38 | `notifyActivity` | `void notifyActivity()` | Reinicia el tiempo de inactividad (como si se pulsara una tecla). |
| 39 | `pageView` | `uint8_t pageView(uint8_t page)`<br>`uint8_t pageView()` | Subvista actual (0..7) de la página. |
| 40 | `pixelMapCount` | `size_t pixelMapCount()` | Cantidad de imágenes registradas. |
| 41 | `popupActive` | `bool popupActive()` | true mientras hay una ventana emergente abierta. |
| 42 | `popupConfirmed` | `bool popupConfirmed(uint8_t id)` | true una vez cuando el usuario confirma con OK la ventana emergente id. |
| 43 | `requestUserRefresh` | `void requestUserRefresh()` | Pide redibujar la página del usuario en la próxima pasada. |
| 44 | `runLed` | `bool runLed()` | Estado del indicador RUN de la pantalla de estado. |
| 45 | `setBar` | `bool setBar(uint8_t fieldId, float value)` | Valor de una barra de la HMI. Solo se redibuja si cambió. |
| 46 | `setBool` | `bool setBool(uint8_t fieldId, bool value)` | Estado sí/no de un campo de la HMI (indicador, icono). Solo se redibuja si cambió. |
| 47 | `setBusLed` | `void setBusLed(bool state)` | Enciende o apaga el indicador BUS (RS-485) de la pantalla de estado. |
| 48 | `setBusLedAuto` | `void setBusLedAuto(bool enabled)` | true: el indicador BUS lo maneja el core según el tráfico RS-485. |
| 49 | `setErrCode` | `bool setErrCode(const char * code)` | Código de error de la aplicación (1..4 letras o números, p. ej. "E01"); vacío o "0" = sin error. |
| 50 | `setErrLed` | `void setErrLed(bool state)` | Enciende o apaga el indicador ERR (para código nuevo, mejor setErrCode()). |
| 51 | `setEthLed` | `void setEthLed(bool state)` | Enciende o apaga el indicador ETH de la pantalla de estado. |
| 52 | `setEthLedAuto` | `void setEthLedAuto(bool enabled)` | true: el indicador ETH lo maneja el core según la red. |
| 53 | `setIconState` | `bool setIconState(uint8_t fieldId, uint8_t state)` | ICON (JWPLC_UI_HAS_ICON): estado 0..N-1. setBool() también vale (0/1). |
| 54 | `setIdleRefreshPeriodMs` | `void setIdleRefreshPeriodMs(uint32_t ms)` | Cada cuánto se refresca la pantalla de estado (ms). |
| 55 | `setIdleReturnButton` | `void setIdleReturnButton(uint8_t buttonId)` | Tecla que vuelve a IDLE con IDLE_RETURN_BUTTON_ONLY. |
| 56 | `setIdleReturnMode` | `void setIdleReturnMode(IdleReturnMode mode)` | Cómo se vuelve a IDLE: IDLE_RETURN_TIMEOUT, IDLE_RETURN_ESC_ONLY, IDLE_RETURN_BUTTON_ONLY o IDLE_RETURN_DISABLED. |
| 57 | `setIdleTimeoutMs` | `void setIdleTimeoutMs(uint32_t timeoutMs)` | Tiempo sin teclas (ms) para volver a IDLE con IDLE_RETURN_TIMEOUT. |
| 58 | `setIdleWakeButton` | `void setIdleWakeButton(uint8_t buttonId)` | Tecla que sale de IDLE con IDLE_WAKE_BUTTON_ONLY (BTN_OK…). |
| 59 | `setIdleWakeMode` | `void setIdleWakeMode(IdleWakeMode mode)` | Cómo se sale de IDLE: IDLE_WAKE_ANY_BUTTON, IDLE_WAKE_BUTTON_ONLY o IDLE_WAKE_DISABLED. |
| 60 | `setPageIndicator` | `void setPageIndicator(bool visible, int16_t x = 282, int16_t y = 3)` | Muestra u oculta el indicador NN/TT y lo ubica en x, y. |
| 61 | `setPageView` | `void setPageView(uint8_t page, uint8_t subView)`<br>`void setPageView(uint8_t subView)` | Cambia la subvista (0..7) de una página sin añadir pestañas al selector. |
| 62 | `setPixelMaps` | `bool setPixelMaps(const JWPLC_UIPixelMap * maps, size_t count)` | Registra las imágenes de la HMI (formato RGB565_RUN, las genera el Designer). |
| 63 | `setPixelMapVisible` | `bool setPixelMapVisible(size_t index, bool visible)` | Muestra u oculta la imagen número index. |
| 64 | `setRunLed` | `void setRunLed(bool state)` | Enciende o apaga el indicador RUN de la pantalla de estado. |
| 65 | `setText` | `bool setText(uint8_t fieldId, const char * value)` | Texto de un campo de la HMI. Solo se redibuja si cambió. |
| 66 | `setTrend` | `bool setTrend(uint8_t fieldId, float value)`<br>`bool setTrend(uint8_t fieldId, float v1, float v2)`<br>`bool setTrend(uint8_t fieldId, float v1, float v2, float v3)` | Agrega una muestra (hasta 3 curvas) a una gráfica de tendencia de la HMI. |
| 67 | `setUserPage` | `void setUserPage(uint8_t page)` | Muestra la página del usuario número page (desde 0). |
| 68 | `setUserPageCount` | `void setUserPageCount(uint8_t count)` | Cantidad de páginas del usuario; con más de 1 aparece el selector NN/TT. |
| 69 | `setUserRefreshMode` | `void setUserRefreshMode(JWPLC_UIRefreshMode mode)` | Modo de refresco de las páginas del usuario (periódico o a pedido con requestUserRefresh()). |
| 70 | `setUserRefreshPeriodMs` | `void setUserRefreshPeriodMs(uint32_t ms)` | Cada cuánto se refrescan las páginas del usuario (ms). |
| 71 | `setValue` | `template <typename T> bool setValue(uint8_t fieldId, T value)`<br>`bool setValue(uint8_t fieldId, bool value)`<br>`bool setValue(uint8_t fieldId, const char * value)` | Valor de un campo de la HMI: número, true/false o texto. Solo se redibuja si cambió. |
| 72 | `showPopup` | `bool showPopup(uint8_t id)`<br>`bool showPopup(JWPLC_UIPopupPreset preset, const char * title, const char * message, const char * code = nullptr, uint16_t autoCloseMs = 0)` | Muestra una ventana emergente: registrada (por id) o rápida (tipo, título, mensaje). |
| 73 | `tft` | `JWPLC_TFTClass & tft()` | Acceso a la pantalla para dibujar (mejor usar JWPLC_TFT directamente). |
| 74 | `userPage` | `uint8_t userPage()` | Página del usuario que se ve (desde 0). |
| 75 | `userPageCount` | `uint8_t userPageCount()` | Cantidad de páginas del usuario. |
| 76 | `userRefreshMode` | `JWPLC_UIRefreshMode userRefreshMode()` | Modo de refresco de las páginas del usuario. |
| 77 | `userRefreshPeriodMs` | `uint32_t userRefreshPeriodMs()` | Periodo de refresco de las páginas del usuario (ms). |

Ocultas: `setEventLog`, `setFields`, `setMenus`, `setPackedPixelMaps`, `setPopups`.

## JWPLC_Ethernet (JWPLC_EthernetClass)

Header `JWPLC_Ethernet.h` · sin #include · 16 funciones en la lista, 18 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `dnsServerIP` | `IPAddress dnsServerIP()` | Servidor DNS. |
| 2 | `gatewayIP` | `IPAddress gatewayIP()` | Puerta de enlace (router). |
| 3 | `hardwarePresent` | `bool hardwarePresent()` | true si el chip W5500 responde. |
| 4 | `isEnabled` | `bool isEnabled()` | true si el Ethernet está habilitado. |
| 5 | `isReady` | `bool isReady()` | true cuando la red está lista: cable conectado e IP asignada. |
| 6 | `lastError` | `JWPLCEthernetError lastError()` | Último error de la red. |
| 7 | `lastErrorString` | `const char * lastErrorString()` | Último error de la red en texto. |
| 8 | `linkStatus` | `EthernetLinkStatus linkStatus()` | Estado del enlace: LinkON, LinkOFF o Unknown. |
| 9 | `linkUp` | `bool linkUp()` | true si el cable de red está conectado (hay enlace). |
| 10 | `localIP` | `IPAddress localIP()` | IP del equipo. |
| 11 | `mac` | `const uint8_t * mac()` | MAC del equipo (6 bytes). |
| 12 | `printStatus` | `void printStatus(Stream & out)` | Imprime el estado de la red, p. ej. JWPLC_Ethernet.printStatus(Serial). |
| 13 | `setStaticIP` | `void setStaticIP(IPAddress localIP, IPAddress dnsIP, IPAddress gatewayIP, IPAddress subnetMask)` | IP fija: IP del equipo, DNS, puerta de enlace y máscara, p. ej. IPAddress(192, 168, 1, 50). |
| 14 | `statusString` | `const char * statusString()` | Estado de la red en texto, para Serial o la pantalla. |
| 15 | `subnetMask` | `IPAddress subnetMask()` | Máscara de red. |
| 16 | `useDHCP` | `void useDHCP()` | Pide la IP al router (DHCP). Es lo que se usa por defecto. |

Ocultas: `begin`, `configure`, `csPin`, `diagnosticCode`, `hardwareStatus`, `isBeginAttempted`, `isBusy`, `maintain`, `mode`, `probeHardware`, `resetPin`, `runtimeState`, `service`, `setMac`, `setResetPin`, `setRetransmissionCount`, `setTimeouts`, `useDefaultMac`.

## JWPLC_ExpansionSlave (JWPLC_ExpansionSlaveClass)

Header `JWPLC_Expansion.h` · agrega #include · 8 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `bool begin()`<br>`bool begin(uint8_t id, uint32_t baud, uint32_t config)` | Arranca como módulo de expansión: sin argumentos usa la configuración de su FRAM (de fábrica ID 247, 115200 8N1); con (id, baudios, config) la fija desde el sketch. |
| 2 | `id` | `uint8_t id()` | ID Modbus del módulo. |
| 3 | `linked` | `bool linked()` | true mientras el maestro se comunica con el módulo. |
| 4 | `locked` | `bool locked()` | true si la configuración la fijó el sketch y el maestro no la puede cambiar. |
| 5 | `outputs` | `uint8_t outputs()` | Salidas actuales (bit 0 = Q1). |
| 6 | `safeActive` | `bool safeActive()` | true si se aplicó el estado seguro (sin maestro). |
| 7 | `setSafeState` | `void setSafeState(uint8_t q, uint8_t mode)` | Antes de begin(id, ...): estado seguro (SAFE_ON/SAFE_OFF…) de la salida q (1..8) si se corta el maestro. |
| 8 | `setWatchdog` | `void setWatchdog(uint16_t ms)` | Tiempo sin el maestro (1000..5000 ms) tras el que se aplica el estado seguro. |

## JWPLC_FRAM (JW_FRAM)

Header `JWPLC_GlobalPeripherals.h` · sin #include · 16 funciones en la lista, 12 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `get` | `template <typename T> bool get(uint32_t addr, T & value)` | Lee una variable (número, struct…) guardada en addr. Ej.: JWPLC_FRAM.get(0, contador). |
| 2 | `isAddressValid` | `bool isAddressValid(uint32_t addr, size_t len = 1)` | true si el rango addr..addr+len-1 cabe en la FRAM. |
| 3 | `put` | `template <typename T> bool put(uint32_t addr, const T & value)` | Guarda una variable (número, struct…) en addr. Ej.: JWPLC_FRAM.put(0, contador). |
| 4 | `read` | `bool read(uint32_t addr, uint8_t * values, size_t count)` | Lee count bytes de addr en values. |
| 5 | `read8` | `uint8_t read8(uint32_t addr)` | Lee un byte de addr. |
| 6 | `readBlock` | `template <typename T> bool readBlock(uint32_t addr, T & value, uint8_t expectedVersion = 1)` | Lee un struct guardado con writeBlock(); false si la cabecera, la versión o la suma no coinciden. |
| 7 | `readCString` | `bool readCString(uint32_t addr, char * buffer, size_t bufferSize, uint8_t maxLen = MAX_TEXT_LENGTH)` | Lee un texto guardado con writeCString() en buffer. |
| 8 | `readString` | `bool readString(uint32_t addr, String & value, uint8_t maxLen = MAX_TEXT_LENGTH)` | Lee un String guardado con writeString(). |
| 9 | `size` | `uint32_t size()` | Tamaño de la FRAM en bytes (8192 en el JWPLC Basic). |
| 10 | `update` | `template <typename T> bool update(uint32_t addr, const T & value)` | Como put(), pero solo escribe si el valor guardado es distinto. |
| 11 | `updateBlock` | `template <typename T> bool updateBlock(uint32_t addr, const T & value, uint8_t version = 1)` | Como writeBlock(), pero solo escribe si el bloque guardado es distinto (cabecera válida, misma versión y mismos datos). Devuelve true si quedó guardado, se haya escrito o no. Sirve para guardar «cuando cambie» sin copia ni memcmp en el sketch: JWPLC_FRAM.updateBlock(DIR_DATOS, datos); |
| 12 | `write` | `bool write(uint32_t addr, const uint8_t * values, size_t count)` | Bajo nivel: escribe count bytes desde values en addr (requiere writeEnable(true)). |
| 13 | `write8` | `bool write8(uint32_t addr, uint8_t value)` | Bajo nivel: escribe un byte en addr (requiere writeEnable(true)). |
| 14 | `writeBlock` | `template <typename T> bool writeBlock(uint32_t addr, const T & value, uint8_t version = 1)` | Guarda un struct con cabecera, versión y suma de control (se valida al leer con readBlock()). |
| 15 | `writeCString` | `bool writeCString(uint32_t addr, const char * str, uint8_t maxLen = MAX_TEXT_LENGTH)` | Guarda un texto en addr (hasta maxLen caracteres). |
| 16 | `writeString` | `bool writeString(uint32_t addr, const String & value)` | Guarda un String en addr (hasta 127 caracteres). |

Ocultas: `addressSize`, `begin`, `clearBusLockCallbacks`, `debugEnabled`, `disableDebug`, `enableDebug`, `getDeviceID`, `getStatusRegister`, `setAddressSize`, `setBusLockCallbacks`, `setStatusRegister`, `writeEnable`.

## JWPLC_HTTP (JWPLC_HTTPClass)

Header `JWPLC_HTTP.h` · agrega #include · 17 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `busy` | `bool busy()` | true mientras la petición está en curso. |
| 2 | `clearHeaders` | `void clearHeaders()` | Quita las cabeceras extra. |
| 3 | `code` | `int code()` | Código HTTP de la última respuesta (200, 404…); negativo si falló la conexión. |
| 4 | `done` | `bool done()` | true una vez cuando la petición terminó (bien o mal). |
| 5 | `errorString` | `const char * errorString()` | Error de la última petición en texto. |
| 6 | `get` | `bool get(const char [] url)`<br>`bool get(const String & url)` | Inicia una petición GET (no espera). false si hay otra en curso o la URL no sirve. |
| 7 | `jsonNumber` | `float jsonNumber(const char [] key)` | Valor numérico de la clave key en la respuesta JSON. |
| 8 | `jsonValue` | `String jsonValue(const char [] key)` | Valor de la clave key en la respuesta JSON, como texto. |
| 9 | `ok` | `bool ok()` | true si la última petición respondió 2xx. |
| 10 | `post` | `bool post(const char [] url, const char [] body, const char [] contentType = "application/json")`<br>`bool post(const String & url, const String & body, const char [] contentType = "application/json")` | Inicia una petición POST con body (no espera). false si hay otra en curso o la URL no sirve. |
| 11 | `requestCount` | `uint32_t requestCount()` | Peticiones hechas desde el arranque. |
| 12 | `response` | `String response()` | Cuerpo de la última respuesta. |
| 13 | `setCACert` | `void setCACert(const char [] pem)` | Certificado CA en PEM para HTTPS con verificación (debe seguir existiendo). |
| 14 | `setHeader` | `bool setHeader(const char [] name, const char [] value)` | Cabeceras extra para las próximas peticiones (por ejemplo "Authorization", "Bearer abc"). |
| 15 | `setInsecure` | `void setInsecure()` | HTTPS sin verificar el certificado (solo pruebas). |
| 16 | `setMaxResponse` | `void setMaxResponse(uint16_t bytes)` | Tamaño máximo de la respuesta que se guarda (bytes). |
| 17 | `setTimeout` | `void setTimeout(uint32_t ms)` | Tiempo máximo para conectar y recibir la respuesta (2 a 60 s; 10 s por defecto). |

## JWPLC_Icons (JWPLC_IconsClass)

Header `JWPLC_Icons.h` · sin #include · 29 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `agitador` | `const JWPLC_UIIcon * agitador(uint8_t size = 24)` | Agitador / mezclador [24, 32, 48, 64 px] |
| 2 | `alarma` | `const JWPLC_UIIcon * alarma(uint8_t size = 24)` | Alarma [24, 32, 48 px] |
| 3 | `baliza` | `const JWPLC_UIIcon * baliza(uint8_t size = 24)` | Torre de señalización [24, 32, 48, 64, 96 px] |
| 4 | `bomba` | `const JWPLC_UIIcon * bomba(uint8_t size = 24)` | Bomba [24, 32, 48, 64 px] |
| 5 | `campana` | `const JWPLC_UIIcon * campana(uint8_t size = 24)` | Campana / bocina [24, 32, 48 px] |
| 6 | `compresor` | `const JWPLC_UIIcon * compresor(uint8_t size = 24)` | Compresor [24, 32, 48 px] |
| 7 | `contacto` | `const JWPLC_UIIcon * contacto(uint8_t size = 24)` | Contacto / interruptor [24, 32, 48 px] |
| 8 | `get` | `const JWPLC_UIIcon * get(const char * iconId, uint8_t size = 24)` | Búsqueda por identificador del catálogo ("motores/motor", "motor", etc.). Ojo: enlaza TODOS los iconos en todos sus tamaños (~280 KB de flash). Para un icono conocido usar su método, p. ej. JWPLC_Icons.motor(48). |
| 9 | `manometro` | `const JWPLC_UIIcon * manometro(uint8_t size = 24)` | Presión [24, 32, 48 px] |
| 10 | `motor` | `const JWPLC_UIIcon * motor(uint8_t size = 24)` | Motor trifásico [24, 32, 48, 64 px] |
| 11 | `motorDosSentidos` | `const JWPLC_UIIcon * motorDosSentidos(uint8_t size = 24)` | Motor dos sentidos [24, 32, 48, 64 px] |
| 12 | `motorreductor` | `const JWPLC_UIIcon * motorreductor(uint8_t size = 24)` | Motorreductor [24, 32, 48, 64 px] |
| 13 | `paroEmergencia` | `const JWPLC_UIIcon * paroEmergencia(uint8_t size = 24)` | Paro de emergencia [24, 32, 48 px] |
| 14 | `piloto` | `const JWPLC_UIIcon * piloto(uint8_t size = 24)` | Piloto luminoso [24, 32, 48, 64 px] |
| 15 | `piston` | `const JWPLC_UIIcon * piston(uint8_t size = 24)` | Pistón neumático [24, 32, 48, 64 px] |
| 16 | `pistonVertical` | `const JWPLC_UIIcon * pistonVertical(uint8_t size = 24)` | Pistón vertical [24, 32, 48, 64 px] |
| 17 | `proximidad` | `const JWPLC_UIIcon * proximidad(uint8_t size = 24)` | Sensor de proximidad [24, 32, 48 px] |
| 18 | `pulsador` | `const JWPLC_UIIcon * pulsador(uint8_t size = 24)` | Pulsador [24, 32, 48 px] |
| 19 | `resistencia` | `const JWPLC_UIIcon * resistencia(uint8_t size = 24)` | Resistencia / calefactor [24, 32, 48 px] |
| 20 | `selector` | `const JWPLC_UIIcon * selector(uint8_t size = 24)` | Selector 0-1 [24, 32, 48 px] |
| 21 | `silo` | `const JWPLC_UIIcon * silo(uint8_t size = 24)` | Silo / tolva [24, 32, 48, 64 px] |
| 22 | `sirena` | `const JWPLC_UIIcon * sirena(uint8_t size = 24)` | Baliza giratoria [24, 32, 48 px] |
| 23 | `tanque` | `const JWPLC_UIIcon * tanque(uint8_t size = 24)` | Tanque (nivel) [24, 32, 48, 64 px] |
| 24 | `termometro` | `const JWPLC_UIIcon * termometro(uint8_t size = 24)` | Temperatura [24, 32, 48 px] |
| 25 | `transportador` | `const JWPLC_UIIcon * transportador(uint8_t size = 24)` | Cinta transportadora [24, 32, 48, 64 px] |
| 26 | `valvula` | `const JWPLC_UIIcon * valvula(uint8_t size = 24)` | Válvula [24, 32, 48, 64 px] |
| 27 | `valvulaMotorizada` | `const JWPLC_UIIcon * valvulaMotorizada(uint8_t size = 24)` | Válvula motorizada [24, 32, 48, 64 px] |
| 28 | `valvulaSolenoide` | `const JWPLC_UIIcon * valvulaSolenoide(uint8_t size = 24)` | Electroválvula [24, 32, 48 px] |
| 29 | `ventilador` | `const JWPLC_UIIcon * ventilador(uint8_t size = 24)` | Ventilador [24, 32, 48, 64 px] |

## JWPLC_IO (JWPLC_IOView)

Header `JWPLC_RuntimeView.h` · sin #include · 8 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `fault` | `uint8_t fault()` | JWPLC_IO_FAULT_NONE si las E/S arrancaron. Si el TCA6424A falló, el core deja EN_IO en 0 (relés deshabilitados) y reintenta cada segundo. |
| 2 | `input` | `bool input(uint8_t index)` | Estado de la entrada index (0..7 = I0_0..I0_7). |
| 3 | `inputs` | `uint8_t inputs()` | Las 8 entradas de una vez (bit 0 = I0_0). |
| 4 | `lastScanMs` | `uint32_t lastScanMs()` | millis() del último barrido de entradas y salidas. |
| 5 | `output` | `bool output(uint8_t index)` | Estado de la salida index (0..7 = Q0_0..Q0_7). |
| 6 | `outputs` | `uint8_t outputs()` | Las 8 salidas de una vez (bit 0 = Q0_0). |
| 7 | `ready` | `bool ready()` | true cuando las entradas y salidas ya arrancaron. |
| 8 | `setOutputs` | `void setOutputs(uint8_t bits)` | Escribe Q0_0..Q0_7 de una vez (bit 0 = Q0_0). Equivale a JWPLC_writeOutputs(bits), con la forma objeto.funcion() del package. |

## JWPLC_MDNS (JWPLC_MDNSClass)

Header `JWPLC_MDNS.h` · agrega #include · 5 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `answerCount` | `uint32_t answerCount()` | Consultas respondidas desde begin() (sirve para comprobar que alguien lo busca). |
| 2 | `begin` | `bool begin(const char [] name)`<br>`bool begin(const String & name)` | Publica el nombre del equipo en la red local: begin("planta1") responde como planta1.local. |
| 3 | `end` | `void end()` | Deja de responder al nombre .local. |
| 4 | `hostname` | `String hostname()` | "planta1.local" (vacío si no hay nombre). |
| 5 | `isRunning` | `bool isRunning()` | true mientras responde al nombre .local. |

## JWPLC_ModbusRTU (JWPLC_ModbusRTUClass)

Header `JWPLC_ModbusRTU.h` · sin #include · 60 funciones en la lista, 22 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `baudRate` | `uint32_t baudRate()` | Velocidad configurada (baudios). |
| 2 | `begin` | `bool begin()`<br>`bool begin(uint8_t slaveId)`<br>`bool begin(uint8_t slaveId, uint32_t baud, uint32_t config)` | Arranca Modbus RTU por RS-485: begin() como maestro; begin(id) o begin(id, baudios, SERIAL_8N1) como esclavo. |
| 3 | `clearMasterResult` | `void clearMasterResult()` | Maestro: borra el resultado de la última transacción. |
| 4 | `coilCount` | `uint16_t coilCount()` | Esclavo: cantidad de bobinas del mapa. |
| 5 | `config` | `uint32_t config()` | Formato de trama (SERIAL_8N1…). |
| 6 | `configString` | `const char * configString()` | Configuración en texto (p. ej. "115200 8N1"). |
| 7 | `discreteInputCount` | `uint16_t discreteInputCount()` | Esclavo: cantidad de entradas discretas del mapa. |
| 8 | `end` | `void end()` | Detiene Modbus RTU. |
| 9 | `getCoil` | `bool getCoil(uint16_t address, bool & value)` | Esclavo: lee la bobina address del mapa en value. false si no existe. |
| 10 | `getDiscreteInput` | `bool getDiscreteInput(uint16_t address, bool & value)` | Esclavo: lee la entrada discreta address del mapa en value. |
| 11 | `getHoldingRegister` | `bool getHoldingRegister(uint16_t address, uint16_t & value)` | Esclavo: lee el registro holding address en value (p. ej. lo que escribió el maestro). |
| 12 | `getInputRegister` | `bool getInputRegister(uint16_t address, uint16_t & value)` | Esclavo: lee el registro de entrada address en value. |
| 13 | `hasCoilWrite` | `bool hasCoilWrite()` | Esclavo: true si el maestro escribió alguna bobina. |
| 14 | `hasValidRequest` | `bool hasValidRequest()` | Esclavo: true si ya llegó alguna petición válida del maestro. |
| 15 | `holdingRegisterCount` | `uint16_t holdingRegisterCount()` | Esclavo: cantidad de registros holding del mapa. |
| 16 | `inputRegisterCount` | `uint16_t inputRegisterCount()` | Esclavo: cantidad de registros de entrada del mapa. |
| 17 | `isReady` | `bool isReady()` | true cuando Modbus RTU está listo. |
| 18 | `lastCoilWriteMs` | `uint32_t lastCoilWriteMs()` | Esclavo: millis() de la última escritura de bobinas. |
| 19 | `lastError` | `JWPLCModbusRTUError lastError()` | Último error. |
| 20 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 21 | `lastValidRequestMs` | `uint32_t lastValidRequestMs()` | Esclavo: millis() de la última petición válida (para detectar maestro caído). |
| 22 | `masterBusy` | `bool masterBusy()` | Maestro: true mientras hay una transacción en curso. |
| 23 | `masterDone` | `bool masterDone()` | Maestro: true una vez cuando termina la transacción (bien o mal). |
| 24 | `masterResult` | `JWPLCModbusRTUError masterResult()` | Maestro: resultado de la última transacción (error o sin error). |
| 25 | `masterSucceeded` | `bool masterSucceeded()` | Maestro: true si la última transacción salió bien. |
| 26 | `printStatus` | `void printStatus(Print & out)` | Imprime el estado, p. ej. printStatus(Serial). |
| 27 | `readCoils` | `bool readCoils(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC01): lee bobinas. Con motor ASYNC inicia y vuelve; con SYNC espera. |
| 28 | `readCoilsSync` | `bool readCoilsSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC01) bloqueante: lee bobinas y espera la respuesta. |
| 29 | `readDiscreteInputs` | `bool readDiscreteInputs(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC02): lee entradas discretas. ASYNC inicia y vuelve; SYNC espera. |
| 30 | `readDiscreteInputsSync` | `bool readDiscreteInputsSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC02) bloqueante: lee entradas discretas y espera la respuesta. |
| 31 | `readHoldingRegisters` | `bool readHoldingRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC03): lee registros holding. ASYNC inicia y vuelve; SYNC espera. |
| 32 | `readHoldingRegistersSync` | `bool readHoldingRegistersSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC03) bloqueante: lee registros holding y espera la respuesta. |
| 33 | `readInputRegisters` | `bool readInputRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC04): lee registros de entrada. ASYNC inicia y vuelve; SYNC espera. |
| 34 | `readInputRegistersSync` | `bool readInputRegistersSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC04) bloqueante: lee registros de entrada y espera la respuesta. |
| 35 | `requestReadCoils` | `bool requestReadCoils(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC01): pide leer quantity bobinas desde startAddress; no espera. Termina cuando masterDone() da true. |
| 36 | `requestReadDiscreteInputs` | `bool requestReadDiscreteInputs(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Maestro (FC02): pide leer entradas discretas; no espera. |
| 37 | `requestReadHoldingRegisters` | `bool requestReadHoldingRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC03): pide leer quantity registros holding desde startAddress en destination; no espera. |
| 38 | `requestReadInputRegisters` | `bool requestReadInputRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Maestro (FC04): pide leer registros de entrada; no espera. |
| 39 | `requestWriteMultipleCoils` | `bool requestWriteMultipleCoils(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint8_t * sourcePacked, uint32_t timeoutMs = 1000)` | Maestro (FC15): pide escribir varias bobinas (bits empaquetados); no espera. |
| 40 | `requestWriteMultipleRegisters` | `bool requestWriteMultipleRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint16_t * source, uint32_t timeoutMs = 1000)` | Maestro (FC16): pide escribir varios registros holding; no espera. |
| 41 | `requestWriteSingleCoil` | `bool requestWriteSingleCoil(uint8_t targetSlaveId, uint16_t address, bool value, uint32_t timeoutMs = 1000)` | Maestro (FC05): pide escribir una bobina; no espera. |
| 42 | `requestWriteSingleRegister` | `bool requestWriteSingleRegister(uint8_t targetSlaveId, uint16_t address, uint16_t value, uint32_t timeoutMs = 1000)` | Maestro (FC06): pide escribir un registro holding; no espera. |
| 43 | `resetStats` | `void resetStats()` | Pone en cero los contadores de stats(). |
| 44 | `setCoil` | `bool setCoil(uint16_t address, bool value)` | Esclavo: escribe la bobina address del mapa. false si no existe. |
| 45 | `setCoils` | `void setCoils(uint8_t * bits, uint16_t count)` | Esclavo: mapa de bobinas (coils) en bits empaquetados; bit 0 del byte 0 = dirección 0. |
| 46 | `setDiscreteInputs` | `void setDiscreteInputs(const uint8_t * bits, uint16_t count)` | Esclavo: mapa de entradas discretas en bits empaquetados; bit 0 del byte 0 = dirección 0. |
| 47 | `setHoldingRegister` | `bool setHoldingRegister(uint16_t address, uint16_t value)` | Esclavo: escribe el registro holding address. false si no existe. |
| 48 | `setHoldingRegisters` | `void setHoldingRegisters(uint16_t * registers, uint16_t count)` | Esclavo: mapa de registros holding (el maestro los lee y escribe). |
| 49 | `setInputRegisters` | `void setInputRegisters(const uint16_t * registers, uint16_t count)` | Esclavo: mapa de registros de entrada (el maestro solo los lee). |
| 50 | `slaveId` | `uint8_t slaveId()` | ID de esclavo configurado (0 = maestro). |
| 51 | `stats` | `const JWPLCModbusRTUStats & stats()` | Contadores de tramas, errores y tiempos. |
| 52 | `task` | `void task()` | Atiende Modbus RTU: llamarlo en cada vuelta de loop(), sin delay(). |
| 53 | `writeMultipleCoils` | `bool writeMultipleCoils(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint8_t * sourcePacked, uint32_t timeoutMs = 1000)` | Maestro (FC15): escribe varias bobinas. ASYNC inicia y vuelve; SYNC espera. |
| 54 | `writeMultipleCoilsSync` | `bool writeMultipleCoilsSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint8_t * sourcePacked, uint32_t timeoutMs = 1000)` | Maestro (FC15) bloqueante: escribe varias bobinas y espera la respuesta. |
| 55 | `writeMultipleRegisters` | `bool writeMultipleRegisters(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint16_t * source, uint32_t timeoutMs = 1000)` | Maestro (FC16): escribe varios registros. ASYNC inicia y vuelve; SYNC espera. |
| 56 | `writeMultipleRegistersSync` | `bool writeMultipleRegistersSync(uint8_t targetSlaveId, uint16_t startAddress, uint16_t quantity, const uint16_t * source, uint32_t timeoutMs = 1000)` | Maestro (FC16) bloqueante: escribe varios registros y espera la respuesta. |
| 57 | `writeSingleCoil` | `bool writeSingleCoil(uint8_t targetSlaveId, uint16_t address, bool value, uint32_t timeoutMs = 1000)` | Maestro (FC05): escribe una bobina. ASYNC inicia y vuelve; SYNC espera. |
| 58 | `writeSingleCoilSync` | `bool writeSingleCoilSync(uint8_t targetSlaveId, uint16_t address, bool value, uint32_t timeoutMs = 1000)` | Maestro (FC05) bloqueante: escribe una bobina y espera la respuesta. |
| 59 | `writeSingleRegister` | `bool writeSingleRegister(uint8_t targetSlaveId, uint16_t address, uint16_t value, uint32_t timeoutMs = 1000)` | Maestro (FC06): escribe un registro. ASYNC inicia y vuelve; SYNC espera. |
| 60 | `writeSingleRegisterSync` | `bool writeSingleRegisterSync(uint8_t targetSlaveId, uint16_t address, uint16_t value, uint32_t timeoutMs = 1000)` | Maestro (FC06) bloqueante: escribe un registro y espera la respuesta. |

Ocultas: `appendCRC`, `asyncMotor`, `bulkRxEnabled`, `checkCRC`, `crc16`, `crcLookupEnabled`, `earlyServerDispatchEnabled`, `effectiveBaudRate`, `engine`, `frameGapMs`, `frameGapUs`, `masterState`, `motor`, `poll`, `queuedTxActive`, `queuedTxEnabled`, `setBulkRxEnabled`, `setCrcLookupEnabled`, `setEarlyServerDispatchEnabled`, `setFrameGapMs`, `setFrameGapUs`, `setQueuedTxEnabled`.

## JWPLC_ModbusTCP (JWPLC_ModbusTCPClass)

Header `JWPLC_ModbusTCP.h` · agrega #include · 29 funciones en la lista, 7 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `beginServer` | `bool beginServer(uint8_t unitId = JWPLC_MODBUS_TCP_DEFAULT_UNIT_ID, uint16_t port = JWPLC_MODBUS_TCP_DEFAULT_PORT)` | Arranca el servidor Modbus TCP (por defecto Unit ID 1, puerto 502). Se atiende solo: loop() no necesita task(). |
| 2 | `clientConnected` | `bool clientConnected()` | true si hay un cliente conectado (SCADA, HMI, PC…). |
| 3 | `clientIdleTimeoutMs` | `uint32_t clientIdleTimeoutMs()` | Tiempo de inactividad antes de cerrar la conexión (ms). |
| 4 | `coilCount` | `uint16_t coilCount()` | Servidor: cantidad de bobinas del mapa. |
| 5 | `discreteInputCount` | `uint16_t discreteInputCount()` | Servidor: cantidad de entradas discretas del mapa. |
| 6 | `getCoil` | `bool getCoil(uint16_t address, bool & value)` | Servidor: lee la bobina address del mapa en value. false si no existe. |
| 7 | `getDiscreteInput` | `bool getDiscreteInput(uint16_t address, bool & value)` | Servidor: lee la entrada discreta address del mapa en value. |
| 8 | `getHoldingRegister` | `bool getHoldingRegister(uint16_t address, uint16_t & value)` | Servidor: lee el registro holding address en value (p. ej. lo que escribió el cliente). |
| 9 | `getInputRegister` | `bool getInputRegister(uint16_t address, uint16_t & value)` | Servidor: lee el registro de entrada address en value. |
| 10 | `holdingRegisterCount` | `uint16_t holdingRegisterCount()` | Servidor: cantidad de registros holding del mapa. |
| 11 | `inputRegisterCount` | `uint16_t inputRegisterCount()` | Servidor: cantidad de registros de entrada del mapa. |
| 12 | `lastError` | `JWPLCModbusTCPError lastError()` | Último error. |
| 13 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 14 | `port` | `uint16_t port()` | Puerto TCP del servidor (502 por defecto). |
| 15 | `printStatus` | `void printStatus(Print & out)` | Imprime el estado, p. ej. printStatus(Serial). |
| 16 | `resetStats` | `void resetStats()` | Pone en cero los contadores de stats(). |
| 17 | `serverEnabled` | `bool serverEnabled()` | true si se llamó beginServer(). |
| 18 | `serverReady` | `bool serverReady()` | true cuando el servidor escucha (red lista). |
| 19 | `setClientIdleTimeoutMs` | `void setClientIdleTimeoutMs(uint32_t timeoutMs)` | Cierra la conexión de un cliente inactivo tras este tiempo (ms; 0 = nunca). |
| 20 | `setCoil` | `bool setCoil(uint16_t address, bool value)` | Servidor: escribe la bobina address del mapa. false si no existe. |
| 21 | `setCoils` | `void setCoils(uint8_t * bits, uint16_t count)` | Servidor: mapa de bobinas (coils) en bits empaquetados; bit 0 del byte 0 = dirección 0. |
| 22 | `setDiscreteInputs` | `void setDiscreteInputs(const uint8_t * bits, uint16_t count)` | Servidor: mapa de entradas discretas en bits empaquetados; bit 0 del byte 0 = dirección 0. |
| 23 | `setHoldingRegister` | `bool setHoldingRegister(uint16_t address, uint16_t value)` | Servidor: escribe el registro holding address. false si no existe. |
| 24 | `setHoldingRegisters` | `void setHoldingRegisters(uint16_t * registers, uint16_t count)` | Servidor: mapa de registros holding (el cliente los lee y escribe). |
| 25 | `setInputRegisters` | `void setInputRegisters(const uint16_t * registers, uint16_t count)` | Servidor: mapa de registros de entrada (el cliente solo los lee). |
| 26 | `setStrictUnitId` | `void setStrictUnitId(bool strict)` | true: responde solo a su Unit ID. Por defecto también responde a 0 y 255. |
| 27 | `stats` | `const JWPLCModbusTCPStats & stats()` | Contadores de tramas, errores y tiempos. |
| 28 | `strictUnitId` | `bool strictUnitId()` | true si responde solo a su Unit ID. |
| 29 | `unitId` | `uint8_t unitId()` | Unit ID del servidor. |

Ocultas: `frameTimeoutMs`, `jwplcSchedulerProfile`, `jwplcSchedulerProfileReset`, `poll`, `serverState`, `setFrameTimeoutMs`, `task`.

## JWPLC_ModbusTCPClient (JWPLC_ModbusTCPClientClass)

Header `JWPLC_ModbusTCP_Client.h` · agrega #include · 27 funciones en la lista, 2 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `bool begin(IPAddress serverIP, uint8_t unitId = JWPLC_MODBUS_TCP_CLIENT_DEFAULT_UNIT_ID, uint16_t port = JWPLC_MODBUS_TCP_CLIENT_DEFAULT_PORT)` | Configura el servidor remoto: IP, Unit ID (1) y puerto (502). La conexión se abre con la primera petición. |
| 2 | `busy` | `bool busy()` | true mientras hay una petición en curso. |
| 3 | `clearResult` | `void clearResult()` | Borra el resultado de la última petición. |
| 4 | `configured` | `bool configured()` | true si se llamó begin(). |
| 5 | `done` | `bool done()` | true una vez cuando termina la petición (bien o mal). |
| 6 | `end` | `void end()` | Cierra la conexión y olvida el servidor. |
| 7 | `exceptionCode` | `uint8_t exceptionCode()` | Código de excepción Modbus de la última respuesta (0 = ninguna). |
| 8 | `printStatus` | `void printStatus(Print & out)` | Imprime el estado, p. ej. printStatus(Serial). |
| 9 | `requestReadCoils` | `bool requestReadCoils(uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Cliente (FC01): pide leer quantity bobinas desde startAddress; no espera. Termina cuando done() da true. |
| 10 | `requestReadDiscreteInputs` | `bool requestReadDiscreteInputs(uint16_t startAddress, uint16_t quantity, uint8_t * destinationPacked, uint32_t timeoutMs = 1000)` | Cliente (FC02): pide leer entradas discretas; no espera. |
| 11 | `requestReadHoldingRegisters` | `bool requestReadHoldingRegisters(uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Cliente (FC03): pide leer quantity registros holding desde startAddress en destination; no espera. |
| 12 | `requestReadInputRegisters` | `bool requestReadInputRegisters(uint16_t startAddress, uint16_t quantity, uint16_t * destination, uint32_t timeoutMs = 1000)` | Cliente (FC04): pide leer registros de entrada; no espera. |
| 13 | `requestWriteMultipleCoils` | `bool requestWriteMultipleCoils(uint16_t startAddress, uint16_t quantity, const uint8_t * sourcePacked, uint32_t timeoutMs = 1000)` | Cliente (FC15): pide escribir varias bobinas (bits empaquetados); no espera. |
| 14 | `requestWriteMultipleRegisters` | `bool requestWriteMultipleRegisters(uint16_t startAddress, uint16_t quantity, const uint16_t * source, uint32_t timeoutMs = 1000)` | Cliente (FC16): pide escribir varios registros holding; no espera. |
| 15 | `requestWriteSingleCoil` | `bool requestWriteSingleCoil(uint16_t address, bool value, uint32_t timeoutMs = 1000)` | Cliente (FC05): pide escribir una bobina; no espera. |
| 16 | `requestWriteSingleRegister` | `bool requestWriteSingleRegister(uint16_t address, uint16_t value, uint32_t timeoutMs = 1000)` | Cliente (FC06): pide escribir un registro holding; no espera. |
| 17 | `resetStats` | `void resetStats()` | Pone en cero los contadores de stats(). |
| 18 | `result` | `JWPLCModbusTCPClientError result()` | Resultado de la última petición. |
| 19 | `resultString` | `const char * resultString()` | Resultado de la última petición en texto. |
| 20 | `serverIP` | `IPAddress serverIP()` | IP del servidor configurado. |
| 21 | `serverPort` | `uint16_t serverPort()` | Puerto del servidor configurado. |
| 22 | `sessionConnected` | `bool sessionConnected()` | true si la conexión TCP con el servidor está abierta. |
| 23 | `state` | `JWPLCModbusTCPClientState state()` | Estado del cliente. |
| 24 | `stats` | `const JWPLCModbusTCPClientStats & stats()` | Contadores de tramas, errores y tiempos. |
| 25 | `succeeded` | `bool succeeded()` | true si la última petición salió bien. |
| 26 | `task` | `void task()` | Atiende el cliente: llamarlo en cada vuelta de loop(), sin delay(). |
| 27 | `unitId` | `uint8_t unitId()` | Unit ID del servidor configurado. |

Ocultas: `poll`, `transactionId`.

## JWPLC_MQTT (JWPLC_MQTTClass)

Header `JWPLC_MQTT.h` · agrega #include · 22 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `void begin()` | Conecta al broker y mantiene la conexión sola (no bloquea). |
| 2 | `droppedCount` | `uint32_t droppedCount()` | Mensajes descartados (cola llena). |
| 3 | `end` | `void end()` | Se desconecta del broker. |
| 4 | `isConnected` | `bool isConnected()` | true si está conectado al broker. |
| 5 | `message` | `String message()` | Texto del mensaje recibido. |
| 6 | `messageFloat` | `float messageFloat()` | Mensaje recibido como número con decimales. |
| 7 | `messageInt` | `long messageInt()` | Mensaje recibido como número entero. |
| 8 | `publish` | `bool publish(const char [] topic, const char [] message, bool retain = false)`<br>`bool publish(const char [] topic, const String & message, bool retain = false)`<br>`bool publish(const char [] topic, float value, uint8_t decimals = 2, bool retain = false)`<br>`bool publish(const char [] topic, double value, uint8_t decimals = 2, bool retain = false)`<br>`bool publish(const char [] topic, int value, bool retain = false)`<br>`bool publish(const char [] topic, long value, bool retain = false)`<br>`bool publish(const char [] topic, unsigned int value, bool retain = false)`<br>`bool publish(const char [] topic, unsigned long value, bool retain = false)`<br>`bool publish(const char [] topic, bool value, bool retain = false)` | Deja el mensaje en cola para el tema (no espera a la red). retain = el broker lo guarda. Números con decimales: 2 por defecto. |
| 9 | `received` | `bool received()` | Pasa al siguiente mensaje recibido: true si hay uno; luego topic() y message() lo dan. |
| 10 | `receivedCount` | `uint32_t receivedCount()` | Mensajes recibidos desde begin(). |
| 11 | `sentCount` | `uint32_t sentCount()` | Mensajes publicados desde begin(). |
| 12 | `setCACert` | `void setCACert(const char [] pem)` | Solo MQTTS: CA propia en PEM (debe seguir existiendo). |
| 13 | `setClientId` | `void setClientId(const char [] id)` | Identificador del equipo en el broker (por defecto "jwplc-" + los 6 últimos dígitos de la MAC). |
| 14 | `setCredentials` | `void setCredentials(const char [] user, const char [] password)` | Usuario y clave del broker. |
| 15 | `setInsecure` | `void setInsecure()` | Solo MQTTS: sin verificar el certificado (solo pruebas). |
| 16 | `setKeepAlive` | `void setKeepAlive(uint16_t seconds)` | Segundos entre pings si no hay tráfico (5 a 300; 30 por defecto). |
| 17 | `setServer` | `void setServer(const char [] host, uint16_t port = 1883, bool tls = false)` | Broker MQTT: puerto 1883 sin TLS; 8883 con TLS (tls = true). |
| 18 | `setWill` | `void setWill(const char [] topic, const char [] offlineMessage = "offline", const char [] onlineMessage = "online")` | Mensaje que el broker publica si el JWPLC se desconecta sin avisar (LWT); al conectar publica onlineMessage (retenido). |
| 19 | `status` | `uint8_t status()` | Estado de la conexión como número (ver statusString()). |
| 20 | `statusString` | `const char * statusString()` | Estado de la conexión en texto. |
| 21 | `subscribe` | `bool subscribe(const char [] topic)`<br>`bool subscribe(const String & topic)` | Tema a escuchar (admite comodines + y #). Se puede llamar antes o después de begin(). |
| 22 | `topic` | `String topic()` | Tema del mensaje recibido (después de received()). |

## JWPLC_NTP (JWPLC_NTPClass)

Header `JWPLC_NTP.h` · agrega #include · 21 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `void begin(float utcOffsetHours = 0, const char [] server = "pool.ntp.org")` | Arranca la hora por internet. utcOffsetHours: Perú -5, Chile -3/-4, México -6 (admite 5.5). Servidor pool.ntp.org por defecto. |
| 2 | `dateString` | `String dateString()` | Fecha en texto: "28/11/2026". |
| 3 | `day` | `uint8_t day()` | Día del mes (1..31). |
| 4 | `end` | `void end()` | Deja de consultar la hora. |
| 5 | `epoch` | `uint32_t epoch()` | Segundos desde 1970 en UTC. |
| 6 | `hour` | `uint8_t hour()` | Hora local (0..23; 0 si todavía no hay hora). |
| 7 | `isSynced` | `bool isSynced()` | true cuando ya hay hora de internet. |
| 8 | `localEpoch` | `uint32_t localEpoch()` | Segundos desde 1970 con la zona horaria aplicada. |
| 9 | `minute` | `uint8_t minute()` | Minuto (0..59). |
| 10 | `month` | `uint8_t month()` | Mes (1..12). |
| 11 | `msSinceSync` | `uint32_t msSinceSync()` | Milisegundos desde la última respuesta del servidor. |
| 12 | `second` | `uint8_t second()` | Segundo (0..59). |
| 13 | `setInterval` | `void setInterval(uint32_t ms)` | Cada cuánto se vuelve a pedir la hora (1 min a 24 h; 1 h por defecto). |
| 14 | `setTimeZone` | `void setTimeZone(float utcOffsetHours)` | Cambia la zona horaria (horas respecto de UTC, p. ej. -5). |
| 15 | `status` | `uint8_t status()` | Estado como número (ver statusString()). |
| 16 | `statusString` | `const char * statusString()` | Estado en texto. |
| 17 | `syncCount` | `uint32_t syncCount()` | Consultas que respondieron desde begin(). |
| 18 | `timeString` | `String timeString()` | Hora en texto: "14:05:09". |
| 19 | `update` | `void update()` | Pide la hora ahora (sin esperar: la tarea la consulta en el siguiente segundo). |
| 20 | `weekday` | `uint8_t weekday()` | Día de la semana: 1 = domingo … 7 = sábado (como JW_RTC). |
| 21 | `year` | `uint16_t year()` | Año (por ejemplo 2026). |

## JWPLC_Red (JWPLC_RedClass)

Header `JWPLC_Red.h` · agrega #include · 12 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `active` | `uint8_t active()` | Red que se usaría para una conexión nueva ahora mismo (RED_NONE si ninguna está lista). |
| 2 | `activeName` | `const char * activeName()` | Nombre de la red activa: "Ethernet", "WiFi" o "Sin red". |
| 3 | `ethernetReady` | `bool ethernetReady()` | true si el cable de red tiene IP. |
| 4 | `isReady` | `bool isReady()` | true si hay alguna red lista para conectar. |
| 5 | `localIP` | `IPAddress localIP()` | IP del equipo en la red activa. |
| 6 | `mode` | `uint8_t mode()` | Modo elegido: RED_MODE_ETHERNET, RED_MODE_WIFI o RED_MODE_AUTO. |
| 7 | `printStatus` | `void printStatus(Stream & out)` | Imprime el estado de las redes, p. ej. JWPLC_Red.printStatus(Serial). |
| 8 | `useAuto` | `void useAuto()` | Elige sola: cable si está conectado; si no, WiFi. |
| 9 | `useEthernet` | `void useEthernet()` | Las conexiones nuevas (HTTP, MQTT, Cloud…) salen por el cable de red (por defecto). |
| 10 | `useWiFi` | `void useWiFi()` | Las conexiones nuevas salen por WiFi (requiere #include <JWPLC_WiFi.h>). |
| 11 | `wifiAvailable` | `bool wifiAvailable()` | true si el sketch incluye JWPLC_WiFi.h. |
| 12 | `wifiReady` | `bool wifiReady()` | true si el WiFi está conectado y tiene IP. |

## JWPLC_RS485 (JWPLC_RS485Class)

Header `JWPLC_RS485.h` · sin #include · 18 funciones en la lista, 15 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `available` | `int available()` | Bytes recibidos esperando lectura. |
| 2 | `baudRate` | `uint32_t baudRate()` | Velocidad configurada (baudios). |
| 3 | `begin` | `bool begin()`<br>`bool begin(uint32_t baud)`<br>`bool begin(uint32_t baud, uint32_t config)` | Abre el RS-485 (A/B). Sin argumentos 115200 8N1; begin(baudios) o begin(baudios, SERIAL_8N1). |
| 4 | `config` | `uint32_t config()` | Formato de trama (SERIAL_8N1…). |
| 5 | `configString` | `const char * configString()` | Configuración en texto (p. ej. "9600 8N1"). |
| 6 | `end` | `void end()` | Cierra el RS-485. |
| 7 | `flush` | `void flush()` | Espera a que salga todo lo enviado. |
| 8 | `hasRecentActivity` | `bool hasRecentActivity(uint32_t windowMs)` | true si hubo tráfico en los últimos windowMs ms. |
| 9 | `isEnabled` | `bool isEnabled()` | true si el RS-485 está abierto. |
| 10 | `isReady` | `bool isReady()` | true cuando el RS-485 está listo. |
| 11 | `lastActivityMs` | `uint32_t lastActivityMs()` | millis() del último byte enviado o recibido. |
| 12 | `lastError` | `JWPLCRS485Error lastError()` | Último error. |
| 13 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 14 | `peek` | `int peek()` | Próximo byte recibido sin sacarlo (-1 si no hay). |
| 15 | `printStatus` | `void printStatus(Print & out)` | Imprime el estado, p. ej. JWPLC_RS485.printStatus(Serial). |
| 16 | `read` | `int read()` | Lee un byte recibido (-1 si no hay). |
| 17 | `statusString` | `const char * statusString()` | Estado en texto. |
| 18 | `write` | `size_t write(uint8_t data)`<br>`size_t write(const uint8_t * buffer, size_t size)` | Envía un byte o un bloque por RS-485 (espera a que salga). |

Ocultas: `apbClockForced`, `autoDirection`, `clockSourceString`, `effectiveBaudRate`, `lastRxActivityMs`, `lastTxActivityMs`, `port`, `queuedWriteSupported`, `readAvailable`, `rxPin`, `serial`, `stream`, `txBufferSize`, `txPin`, `writeQueued`.

## JWPLC_RTC (JW_RTC)

Header `JWPLC_GlobalPeripherals.h` · sin #include · 34 funciones en la lista, 17 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `clearAlarm1Flag` | `bool clearAlarm1Flag()` | Borra el aviso de la alarma 1. |
| 2 | `clearAlarm2Flag` | `bool clearAlarm2Flag()` | Borra el aviso de la alarma 2. |
| 3 | `clearAlarmFlags` | `bool clearAlarmFlags()` | Borra los avisos de ambas alarmas. |
| 4 | `clearError` | `void clearError()` | Borra el último error. |
| 5 | `daysInMonth` | `uint8_t daysInMonth(uint16_t year, uint8_t month)` | Días del mes (28..31). |
| 6 | `fromBuildTime` | `bool fromBuildTime(const char* buildDate, const char* buildTime, DateTime& dt)` | Fecha y hora de compilación en dt. |
| 7 | `fromUnix` | `bool fromUnix(uint32_t unixTime, DateTime& dt)` | Convierte segundos desde 1970 a fecha y hora. |
| 8 | `getAlarm1Flag` | `bool getAlarm1Flag(bool& fired)` | Lee si la alarma 1 se disparó. |
| 9 | `getAlarm2Flag` | `bool getAlarm2Flag(bool& fired)` | Lee si la alarma 2 se disparó. |
| 10 | `isLeapYear` | `bool isLeapYear(uint16_t year)` | true si el año es bisiesto. |
| 11 | `isPresent` | `bool isPresent()` | true si el reloj responde. |
| 12 | `isTimeValid` | `bool isTimeValid()` | true si la hora del reloj es válida (no se detuvo). |
| 13 | `isValidDateTime` | `bool isValidDateTime(const DateTime& dt)` | true si la fecha y hora de dt existen. |
| 14 | `lastError` | `Error lastError()` | Último error. |
| 15 | `lastErrorString` | `const __FlashStringHelper* lastErrorString()` | Texto del último error, sin escribir «JW_RTC::» en el sketch: Serial.println(rtc.lastErrorString()); |
| 16 | `lostPower` | `bool lostPower()` | true si el reloj se detuvo (pila agotada o primer arranque). |
| 17 | `now` | `DateTime now()` | Fecha y hora actuales (campo valid = false si falló). |
| 18 | `nvramRead` | `bool nvramRead(uint8_t addr, uint8_t* data, size_t len)` | Lee len bytes de la memoria del reloj (236 bytes con pila). |
| 19 | `nvramReadByte` | `bool nvramReadByte(uint8_t addr, uint8_t& value)` | Lee un byte de la memoria del reloj. |
| 20 | `nvramReadObject` | `template <typename T> bool nvramReadObject(uint8_t addr, T& value)` | Lee una variable guardada en la memoria del reloj. |
| 21 | `nvramWrite` | `bool nvramWrite(uint8_t addr, const uint8_t* data, size_t len)` | Escribe len bytes en la memoria del reloj (236 bytes con pila). |
| 22 | `nvramWriteByte` | `bool nvramWriteByte(uint8_t addr, uint8_t value)` | Escribe un byte en la memoria del reloj. |
| 23 | `nvramWriteObject` | `template <typename T> bool nvramWriteObject(uint8_t addr, const T& value)` | Guarda una variable en la memoria del reloj. |
| 24 | `read` | `bool read(DateTime& dt)` | Lee fecha y hora en dt. false si falla. |
| 25 | `readTemperatureC` | `bool readTemperatureC(float& tempC)` | Temperatura interna del reloj en °C. |
| 26 | `readTemperatureCentiC` | `bool readTemperatureCentiC(int16_t& tempCenti)` | Temperatura interna en centésimas de °C. |
| 27 | `readUnix` | `bool readUnix(uint32_t& unixTime)` | Lee la hora como segundos desde 1970. |
| 28 | `setAlarm1` | `bool setAlarm1(const Alarm1Config& cfg)` | Configura la alarma 1 (con segundos). |
| 29 | `setAlarm2` | `bool setAlarm2(const Alarm2Config& cfg)` | Configura la alarma 2 (al minuto). |
| 30 | `setClock` | `bool setClock(uint32_t frequencyHz)` | Velocidad del bus I2C (Hz). |
| 31 | `setFromBuildTime` | `bool setFromBuildTime(const char* buildDate = __DATE__, const char* buildTime = __TIME__)` | Pone el RTC en la fecha y hora en que se compiló el sketch. __DATE__ y __TIME__ se expanden en el archivo que llama (el sketch), no en la librería, así que es la hora de esa compilación: if (!rtc.isTimeValid()) rtc.setFromBuildTime(); |
| 32 | `toUnix` | `uint32_t toUnix(const DateTime& dt)` | Convierte fecha y hora a segundos desde 1970. |
| 33 | `write` | `bool write(const DateTime& dt)` | Pone la fecha y hora de dt en el reloj. |
| 34 | `writeUnix` | `bool writeUnix(uint32_t unixTime)` | Pone la hora desde segundos desde 1970. |

Ocultas: `begin`, `beginWithPins`, `clearOscillatorStopFlag`, `enableAlarmInterrupts`, `errorToString`, `forceTemperatureConversion`, `get32kHzOutput`, `getAgingOffset`, `readControl`, `readStatus`, `set32kHzOutput`, `setAgingOffset`, `setSquareWave`, `updateControl`, `updateStatus`, `writeControl`, `writeStatus`.

## JWPLC_Runtime (JWPLC_RuntimeClass)

Header `JWPLC_Runtime.h` · agrega #include · 14 funciones en la lista, 1 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `bool begin()` | Activa el modo Runtime: lee el programa de la FRAM, aplica la política de arranque y toma las salidas Q, la botonera y la pantalla USER. |
| 2 | `block` | `bool block(uint8_t number)` | Salida del bloque B01.. del programa. |
| 3 | `blockCount` | `uint8_t blockCount()` | Cantidad de bloques del programa. |
| 4 | `blockSeconds` | `float blockSeconds(uint8_t number)` | Tiempo transcurrido (s) del temporizador número number. |
| 5 | `counter` | `int32_t counter(uint8_t number)` | Cuenta del contador número number. |
| 6 | `hasHMI` | `bool hasHMI()` | true si el programa tiene página HMI. |
| 7 | `input` | `bool input(uint8_t number)` | Entrada I1..I8 del programa en marcha. |
| 8 | `isRunning` | `bool isRunning()` | true si el programa está en marcha. |
| 9 | `loadDemo` | `void loadDemo(uint8_t demo)` | Como loadDemoIfEmpty(), pero también reemplaza el programa de la FRAM si es otro (por nombre): al subir el ejemplo se ve ese programa aunque la placa tuviera la «Demo feria». Si la FRAM ya lo tiene, se conserva tal cual (parámetros cambiados en el panel incluidos). |
| 10 | `loadDemoIfEmpty` | `void loadDemoIfEmpty(bool enable, uint8_t demo = RUNTIME_DEMO_FERIA)` | Si la FRAM no tiene programa, carga un ejemplo: RUNTIME_DEMO_FERIA, RUNTIME_DEMO_INTERMITENTE o RUNTIME_DEMO_ESCALONADO. |
| 11 | `marker` | `bool marker(uint8_t number)` | Marca M1..M8 del programa en marcha. |
| 12 | `output` | `bool output(uint8_t number)` | Salida Q1..Q8 del programa en marcha. |
| 13 | `run` | `void run()` | Pone el programa en marcha (RUN). |
| 14 | `stop` | `void stop()` | Detiene el programa (STOP). |

Ocultas: `setHMI`.

## JWPLC_SD (JW_SD)

Header `JWPLC_GlobalPeripherals.h` · sin #include · 14 funciones en la lista, 11 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `cardSize` | `uint64_t cardSize()` | Capacidad de la tarjeta en bytes. |
| 2 | `cardType` | `uint8_t cardType()` | Tipo de tarjeta (SD, SDHC…). |
| 3 | `exists` | `bool exists(const char * path)` | true si existe el archivo o la carpeta path (p. ej. "/datos.csv"). |
| 4 | `isCardPresent` | `bool isCardPresent()` | true si hay una microSD insertada. |
| 5 | `isEnabled` | `bool isEnabled()` | true si la microSD está habilitada. |
| 6 | `isReady` | `bool isReady()` | true si la microSD está montada y lista. |
| 7 | `lastError` | `JW_SDError lastError()` | Último error. |
| 8 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 9 | `mkdir` | `bool mkdir(const char * path)` | Crea la carpeta path. |
| 10 | `open` | `JWPLCFile open(const char * path, const char * mode = FILE_READ)`<br>`JWPLCFile open(const char * path, uint8_t mode = FILE_READ)` | Abre un archivo: FILE_READ, FILE_WRITE o FILE_APPEND. Cerrarlo con .close() al terminar. |
| 11 | `remove` | `bool remove(const char * path)` | Borra el archivo path. |
| 12 | `rename` | `bool rename(const char * pathFrom, const char * pathTo)` | Renombra o mueve un archivo. |
| 13 | `rmdir` | `bool rmdir(const char * path)` | Borra la carpeta path (vacía). |
| 14 | `setEnabled` | `void setEnabled(bool enabled)` | Habilita o deshabilita el uso de la microSD. |

Ocultas: `activeDataLogs`, `begin`, `configure`, `lock`, `openNative`, `operationTimeout`, `serviceDataLogs`, `setBusLockCallbacks`, `setDetectPin`, `setOperationTimeout`, `unlock`.

## JWPLC_TFT (JWPLC_TFTClass)

Header `JWPLC_TFT.h` · sin #include · 38 funciones en la lista, 13 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `cursorX` | `int16_t cursorX()` | Posición x del cursor de texto. |
| 2 | `cursorY` | `int16_t cursorY()` | Posición y del cursor de texto. |
| 3 | `drawCircle` | `bool drawCircle(int16_t x, int16_t y, int16_t radius, uint16_t color, uint32_t timeoutMs = 50)` | Borde de círculo con centro en x, y. |
| 4 | `drawEllipse` | `bool drawEllipse(int16_t x, int16_t y, int16_t rx, int16_t ry, uint16_t color, uint32_t timeoutMs = 50)` | Borde de elipse con centro en x, y y semiejes rx, ry. |
| 5 | `drawFastHLine` | `bool drawFastHLine(int16_t x, int16_t y, int16_t w, uint16_t color, uint32_t timeoutMs = 50)` | Línea horizontal desde x, y de w píxeles. |
| 6 | `drawFastVLine` | `bool drawFastVLine(int16_t x, int16_t y, int16_t h, uint16_t color, uint32_t timeoutMs = 50)` | Línea vertical desde x, y de h píxeles. |
| 7 | `drawLine` | `bool drawLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint16_t color, uint32_t timeoutMs = 50)` | Línea de (x0, y0) a (x1, y1). |
| 8 | `drawPixel` | `bool drawPixel(int16_t x, int16_t y, uint16_t color, uint32_t timeoutMs = 50)` | Un píxel en x, y. |
| 9 | `drawPolyline` | `bool drawPolyline(const int16_t * xy, size_t points, uint8_t width, uint16_t color, uint16_t background = JWPLC_TFT_BLACK, uint32_t timeoutMs = 50)` | Polilínea de `points` vértices en `xy` = {x0, y0, x1, y1, ...}. Con width <= 1 usa líneas finas; si no, drawWideLine. Un solo lock SPI. |
| 10 | `drawRect` | `bool drawRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, uint32_t timeoutMs = 50)` | Borde de rectángulo en x, y de w x h píxeles. |
| 11 | `drawRoundRect` | `bool drawRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color, uint32_t timeoutMs = 50)` | Borde de rectángulo con esquinas redondeadas (radius). |
| 12 | `drawString` | `int16_t drawString(const char * text, int16_t x, int16_t y, uint32_t timeoutMs = 50)` | Dibuja texto anclado en (x, y) según el datum. Devuelve el ancho dibujado o -1 si no se pudo adquirir el bus. |
| 13 | `drawTriangle` | `bool drawTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color, uint32_t timeoutMs = 50)` | Borde de triángulo con vértices (x0, y0), (x1, y1), (x2, y2). |
| 14 | `drawWideLine` | `bool drawWideLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1, uint8_t width, uint16_t color, uint16_t background = JWPLC_TFT_BLACK, uint32_t timeoutMs = 50)` | Línea gruesa (width) con bordes suavizados sobre el color background. |
| 15 | `fillCircle` | `bool fillCircle(int16_t x, int16_t y, int16_t radius, uint16_t color, uint32_t timeoutMs = 50)` | Círculo relleno con centro en x, y. |
| 16 | `fillEllipse` | `bool fillEllipse(int16_t x, int16_t y, int16_t rx, int16_t ry, uint16_t color, uint32_t timeoutMs = 50)` | Elipse rellena con centro en x, y y semiejes rx, ry. |
| 17 | `fillRect` | `bool fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color, uint32_t timeoutMs = 50)` | Rectángulo relleno en x, y de w x h píxeles. |
| 18 | `fillRoundRect` | `bool fillRoundRect(int16_t x, int16_t y, int16_t w, int16_t h, int16_t radius, uint16_t color, uint32_t timeoutMs = 50)` | Rectángulo relleno con esquinas redondeadas (radius). |
| 19 | `fillScreen` | `bool fillScreen(uint16_t color, uint32_t timeoutMs = 50)` | Pinta toda la pantalla de un color (JWPLC_TFT_BLACK…). |
| 20 | `fillTriangle` | `bool fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color, uint32_t timeoutMs = 50)` | Triángulo relleno con vértices (x0, y0), (x1, y1), (x2, y2). |
| 21 | `font` | `const JWPLC_TFTFont & font()` | Fuente activa. |
| 22 | `fontHeight` | `int16_t fontHeight()` | Alto en píxeles de la fuente activa. |
| 23 | `height` | `int16_t height()` | Alto de la pantalla en píxeles (170). |
| 24 | `isReady` | `bool isReady()` | true cuando la pantalla está lista para dibujar. |
| 25 | `setCursor` | `void setCursor(int16_t x, int16_t y)` | Posición del texto para print(). |
| 26 | `setFont` | `void setFont(const JWPLC_TFTFont & font)` | Fuente activa para print() y drawString(). Con FreeFonts el origen de print()/setCursor() es la línea base; drawString() con datum TOP_* no. Restaurar JWPLC_FONT_GLCD al terminar (JWPLC_Display dibuja en GLCD). |
| 27 | `setTextColor` | `void setTextColor(uint16_t foreground)`<br>`void setTextColor(uint16_t foreground, uint16_t background)` | Color del texto; con dos colores, también el fondo (para borrar lo anterior). |
| 28 | `setTextDatum` | `void setTextDatum(JWPLC_TFTDatum datum)` | Punto de anclaje de drawString(): DATUM_TOP_LEFT, DATUM_MIDDLE_CENTER… |
| 29 | `setTextPadding` | `void setTextPadding(uint16_t width)` | Ancho mínimo que drawString() rellena con el color de fondo. |
| 30 | `setTextSize` | `void setTextSize(uint8_t size)` | Tamaño del texto (1 = normal, 2 = doble…). |
| 31 | `setTextWrap` | `void setTextWrap(bool wrapX, bool wrapY = false)` | true: el texto que no cabe pasa a la línea siguiente. |
| 32 | `textBackground` | `uint16_t textBackground()` | Color de fondo del texto. |
| 33 | `textColor` | `uint16_t textColor()` | Color del texto. |
| 34 | `textDatum` | `JWPLC_TFTDatum textDatum()` | Punto de anclaje de drawString(). |
| 35 | `textPadding` | `uint16_t textPadding()` | Ancho mínimo que drawString() rellena con el fondo. |
| 36 | `textSize` | `uint8_t textSize()` | Tamaño del texto. |
| 37 | `textWidth` | `int16_t textWidth(const char * text)` | Ancho en píxeles que ocupará text con la fuente activa. |
| 38 | `width` | `int16_t width()` | Ancho de la pantalla en píxeles (320). |

Ocultas: `batchActive`, `begin`, `beginBatch`, `clipActive`, `endBatch`, `getTextBounds`, `panel`, `panelInfo`, `pushImage`, `resetClip`, `rotation`, `setClipRect`, `write`.

## JWPLC_Time (JWPLC_TimeView)

Header `JWPLC_RuntimeView.h` · sin #include · 11 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `day` | `uint8_t day()` | Día del mes (1..31). |
| 2 | `dayOfWeek` | `uint8_t dayOfWeek()` | Día de la semana. |
| 3 | `hour` | `uint8_t hour()` | Hora actual (0..23). |
| 4 | `lastUpdateMs` | `uint32_t lastUpdateMs()` | millis() de la última lectura del RTC. |
| 5 | `lostPower` | `bool lostPower()` | true si el RTC perdió la hora (pila agotada o primer arranque). |
| 6 | `minute` | `uint8_t minute()` | Minuto actual (0..59). |
| 7 | `month` | `uint8_t month()` | Mes (1..12). |
| 8 | `present` | `bool present()` | true si el reloj (RTC) responde. |
| 9 | `second` | `uint8_t second()` | Segundo actual (0..59). |
| 10 | `valid` | `bool valid()` | true si la hora del RTC es válida. |
| 11 | `year` | `uint16_t year()` | Año (por ejemplo 2026). |

## JWPLC_Web (JWPLC_WebClass)

Header `JWPLC_Web.h` · agrega #include · 18 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `activeAlarms` | `uint8_t activeAlarms()` | Cuántas alarmas están encendidas ahora. |
| 2 | `addAlarm` | `bool addAlarm(const char * id, const char * text, uint8_t priority = WEB_ALARMA_MEDIA)` | Declara una alarma (en setup): id, texto y prioridad WEB_ALARMA_BAJA/MEDIA/ALTA. |
| 3 | `alarmActive` | `bool alarmActive(const char * id)` | true si la alarma con ese id está encendida. |
| 4 | `allowKeys` | `void allowKeys(bool allow)` | Página «Pantalla»: la TFT en vivo. Teclas permitidas (rol Operador). |
| 5 | `begin` | `bool begin(const char * deviceName = "JWPLC Basic", uint16_t port = 80)`<br>`bool begin(const String & deviceName, uint16_t port = 80)` | Arranca el panel web (puerto 80 por defecto) con el nombre del equipo. Escucha en cuanto la red tiene IP. |
| 6 | `hasUsers` | `bool hasUsers()` | true si el equipo ya tiene usuarios creados. |
| 7 | `isRunning` | `bool isRunning()` | true si el panel web ya está escuchando. |
| 8 | `keysAllowed` | `bool keysAllowed()` | true si la página «Pantalla» permite usar las teclas. |
| 9 | `pairingCode` | `String pairingCode()` | Primer ingreso: código de 6 dígitos para crear el administrador. Vacío si el equipo ya tiene usuarios. Cambia cada 60 s. |
| 10 | `pairingURL` | `String pairingURL()` | Dirección con el código incluido (para un QR): "http://IP/?c=123456". |
| 11 | `port` | `uint16_t port()` | Puerto TCP del panel (80 por defecto). |
| 12 | `publish` | `JWPLC_WebVar publish(const char * id, bool & variable)`<br>`JWPLC_WebVar publish(const char * id, int & variable)`<br>`JWPLC_WebVar publish(const char * id, long & variable)`<br>`JWPLC_WebVar publish(const char * id, unsigned long & variable)`<br>`JWPLC_WebVar publish(const char * id, float & variable)` | Publica una variable global del sketch en el panel. Se configura encadenando: .label() .unit() .range() .writable() .trend(). |
| 13 | `resetUsers` | `void resetUsers()` | Borra todos los usuarios y sesiones (recuperación desde el equipo, p. ej. manteniendo una tecla al encender). El próximo ingreso pide código otra vez. |
| 14 | `sessions` | `uint8_t sessions()` | Sesiones abiertas en el panel. |
| 15 | `setAlarm` | `void setAlarm(const char * id, bool active)` | Enciende o apaga una alarma declarada (en el loop): setAlarm("baja", presion < 1.0). |
| 16 | `trendEvery` | `void trendEvery(uint16_t seconds)` | Cada cuántos segundos se guarda un punto de tendencia (1 a 3600, por defecto 5). Hay 120 puntos por variable: con 5 s, los últimos 10 minutos. |
| 17 | `url` | `String url()` | Dirección para el navegador, p. ej. "http://192.168.1.50/" (vacía sin IP). |
| 18 | `viewerConnected` | `bool viewerConnected()` | Hay alguien mirando la pantalla en vivo (pidió un cuadro en los últimos 3 s). |

## JWPLC_WiFi (JWPLC_WiFiClass)

Header `JWPLC_WiFi.h` · agrega #include · 25 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `accessPointClients` | `uint8_t accessPointClients()` | Cuántos equipos están conectados a la red propia del PLC. |
| 2 | `accessPointIP` | `IPAddress accessPointIP()` | IP del PLC en su red propia (192.168.4.1). |
| 3 | `accessPointNetwork` | `const char * accessPointNetwork()` | Nombre de la red propia del PLC. |
| 4 | `accessPointReady` | `bool accessPointReady()` | true si la red propia del PLC está activa. |
| 5 | `connect` | `bool connect(const char * network, const char * password = "")`<br>`bool connect(const String & network, const String & password)` | Conecta a la red WiFi (DHCP salvo setStaticIP antes). false si el nombre está vacío o pasa de 32, o la clave de 63. |
| 6 | `disconnect` | `void disconnect()` | Se desconecta de la red WiFi y deja de reintentar. |
| 7 | `dnsServerIP` | `IPAddress dnsServerIP()` | Servidor DNS de la red WiFi. |
| 8 | `gatewayIP` | `IPAddress gatewayIP()` | Puerta de enlace de la red WiFi. |
| 9 | `isReady` | `bool isReady()` | true si está conectado y con IP. |
| 10 | `localIP` | `IPAddress localIP()` | IP del PLC en la red WiFi. |
| 11 | `macAddress` | `String macAddress()` | MAC del WiFi en texto, p. ej. "24:0A:C4:12:34:56". |
| 12 | `network` | `const char * network()` | Nombre de la red pedida en connect(). |
| 13 | `printStatus` | `void printStatus(Stream & out)` | Imprime el estado completo del WiFi: printStatus(Serial). |
| 14 | `qrText` | `String qrText()` | Texto para el QR «unirse a la red» del punto de acceso, en el mismo formato que el preset WIFI del HMI Designer: WIFI:T:WPA;S:<red>;P:<clave>;; (o T:nopass). Vacío sin punto de acceso. Para un QR VARIABLE del Designer: JWPLC_WiFi.qrText().toCharArray(qrTexto, sizeof(qrTexto)); |
| 15 | `reconnects` | `uint32_t reconnects()` | Cuántas veces se volvió a conectar desde el primer connect(). |
| 16 | `rssi` | `int32_t rssi()` | Señal en dBm (0 sin conexión). |
| 17 | `setHostname` | `void setHostname(const char * name)` | Nombre del equipo en la red (por defecto "jwplc-" + 4 hex de la MAC). |
| 18 | `setStaticIP` | `void setStaticIP(IPAddress ip, IPAddress gateway, IPAddress subnet, IPAddress dns)` | Dirección fija: ip, puerta de enlace, máscara y DNS. Se aplica en la próxima conexión. |
| 19 | `signalPercent` | `uint8_t signalPercent()` | Señal aproximada de 0 a 100 %. |
| 20 | `startAccessPoint` | `bool startAccessPoint(const char * network, const char * password = "")`<br>`bool startAccessPoint(const String & network, const String & password)` | Crea la red propia del PLC (IP 192.168.4.1). Clave vacía = abierta; si no, de 8 a 63 caracteres. |
| 21 | `state` | `uint8_t state()` | Estado: WIFI_STATE_OFF, _CONNECTING, _READY, _WRONG_PASSWORD, _NO_NETWORK o _LOST. |
| 22 | `statusString` | `const char * statusString()` | Estado en texto, para mostrarlo en pantalla o en Serial. |
| 23 | `stopAccessPoint` | `void stopAccessPoint()` | Apaga la red propia del PLC. |
| 24 | `subnetMask` | `IPAddress subnetMask()` | Máscara de subred de la red WiFi. |
| 25 | `useDHCP` | `void useDHCP()` | Dirección: DHCP (por defecto) o fija. Se aplica en la próxima conexión. |

# Clases que declara el sketch

## JW_DWIN (variable del sketch, p. ej. `JW_DWIN x;` → `x.`)

Header `JW_DWIN.h` · agrega #include · 13 funciones en la lista, 14 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `begin` | `bool begin()` | Inicia la comunicación con la pantalla DWIN por su transporte (RS-485 o USB). |
| 2 | `checkKey` | `void checkKey(DWIN_Key & key)` | Lee un botón tipo Key; si se pulsó, activa key.Enable y lo resetea en la pantalla. |
| 3 | `currentPage` | `uint16_t currentPage()` | Última página fijada con setPage(). |
| 4 | `enableTouch` | `template <typename T> void enableTouch(T & obj, uint16_t newState, bool force = false)` | Habilita o deshabilita un control táctil (DWIN_Key o DWIN_Value) en la pantalla. |
| 5 | `isOnline` | `bool isOnline()` | true si la pantalla responde. |
| 6 | `keyEncoder` | `void keyEncoder(DWIN_Key & minus, DWIN_Key & plus, uint32_t & count, uint32_t minv, uint32_t maxv)` | Sube o baja count entre minv y maxv con dos teclas (Minus / Plus), con vuelta circular. |
| 7 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 8 | `readValue` | `bool readValue(DWIN_Value & obj, bool debug = false)` | Lee un valor desde la pantalla. Devuelve true si cambió (ver isConfirmed()). |
| 9 | `reconnected` | `bool reconnected()` | true una sola vez tras volver a comunicar con la DWIN. |
| 10 | `sendText` | `bool sendText(DWIN_String & obj, const String & newText, bool forceSend = false)` | Envía texto a un campo string fijo. Devuelve true si quedó confirmado. |
| 11 | `sendValue` | `void sendValue(DWIN_Value & obj, uint16_t newValue, bool forceSend = false, bool debug = false)` | Escribe un valor numérico en el VP del objeto (solo si cambió, salvo forceSend). |
| 12 | `setDebug` | `void setDebug(bool enable)`<br>`void setDebug(Stream & out, uint16_t mask = DWIN_DBG_ALL)` | Activa la depuración por Serial (o por el Stream indicado, con su máscara DWIN_DBG_*). |
| 13 | `setPage` | `bool setPage(uint16_t page)` | Cambia de página en la pantalla DWIN. |

Ocultas: `checkKeys`, `debugMask`, `failureCount`, `invalidateCache`, `isConfirmed`, `lastSuccessMs`, `readRegister`, `readRegisters`, `readValues`, `setDebugMask`, `setOfflinePolicy`, `setTouchDelay`, `withDebug`, `writeRegister`.

## JWPLC_TLSClient (variable del sketch, p. ej. `JWPLC_TLSClient x;` → `x.`)

Header `JWPLC_TLS.h` · agrega #include · 15 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `available` | `int available()` | Bytes recibidos listos para leer. |
| 2 | `connect` | `int connect(const char * host, uint16_t port)`<br>`int connect(IPAddress ip, uint16_t port)` | Conecta con cifrado TLS: connect("servidor.com", 443). Devuelve 1 si quedó cifrado; por IP solo con setInsecure(). |
| 3 | `connected` | `uint8_t connected()` | 1 si la conexión sigue abierta. |
| 4 | `errorString` | `const char * errorString()` | Motivo del último fallo en texto, para mostrarlo en pantalla o en Serial. |
| 5 | `flush` | `void flush()` | Espera a que salga lo enviado. |
| 6 | `lastError` | `uint8_t lastError()` | Motivo del último fallo: TLS_OK, TLS_ERROR_NO_NETWORK, _HANDSHAKE, _CERTIFICATE, _MEMORY, _CA o _CLOSED. |
| 7 | `network` | `uint8_t network()` | Red por la que va la conexión: RED_ETHERNET, RED_WIFI o RED_NONE. |
| 8 | `peek` | `int peek()` | Mira el siguiente byte sin sacarlo; -1 si no hay datos. |
| 9 | `read` | `int read()`<br>`int read(uint8_t * buf, size_t size)` | Lee un byte (o un bloque en buf); -1 si no hay datos. |
| 10 | `setCACert` | `void setCACert(const char [] pem)` | Usa otra CA en texto PEM (const char[] global que siga existiendo) en lugar de las raíces de Let's Encrypt. |
| 11 | `setHandshakeTimeout` | `void setHandshakeTimeout(uint32_t ms)` | Tiempo máximo del saludo TLS en connect(), en ms (10000 por defecto). |
| 12 | `setInsecure` | `void setInsecure()` | NO verifica el certificado del servidor: solo para pruebas. |
| 13 | `stop` | `void stop()` | Cierra la conexión y libera la memoria del TLS. |
| 14 | `useDefaultCA` | `void useDefaultCA()` | Vuelve a las raíces de Let's Encrypt que trae la librería (las de JW Cloud). |
| 15 | `write` | `size_t write(uint8_t b)`<br>`size_t write(const uint8_t * buf, size_t size)` | Envía bytes por la conexión cifrada. |

## JWPLCDataLog (variable del sketch, p. ej. `JWPLCDataLog x;` → `x.`)

Header `JW_SD.h` · sin #include · 21 funciones en la lista, 0 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `acceptedBytes` | `uint64_t acceptedBytes()` | Bytes aceptados desde begin(). |
| 2 | `acceptedWrites` | `uint32_t acceptedWrites()` | Escrituras aceptadas desde begin(). |
| 3 | `begin` | `bool begin(JW_SD & storage, const char * path)`<br>`bool begin(JW_SD & storage, const char * path, size_t bufferSize, size_t commitThresholdBytes, uint32_t commitTimeoutMs)`<br>`bool begin(JW_SD & storage, const char * path, const JW_SDDataLogConfig & config)` | Abre el registro en la microSD: begin(JWPLC_SD, "/datos.csv"). Opcional: tamaño del búfer, bytes y ms para guardar. |
| 4 | `bufferSize` | `size_t bufferSize()` | Tamaño del búfer en bytes. |
| 5 | `close` | `bool close(bool commitPending = true)` | Cierra el registro (guarda lo pendiente salvo commitPending = false). |
| 6 | `commit` | `bool commit()` | Guarda ya en la microSD lo que está en el búfer. |
| 7 | `commitCount` | `uint32_t commitCount()` | Guardados hechos. |
| 8 | `committedBytes` | `uint64_t committedBytes()` | Bytes ya guardados en la microSD. |
| 9 | `commitThreshold` | `size_t commitThreshold()` | Bytes acumulados que disparan el guardado. |
| 10 | `commitTimeout` | `uint32_t commitTimeout()` | Tiempo máximo en ms antes de guardar lo acumulado. |
| 11 | `failedCommits` | `uint32_t failedCommits()` | Guardados que fallaron. |
| 12 | `freeBytes` | `size_t freeBytes()` | Bytes libres en el búfer. |
| 13 | `isActive` | `bool isActive()` | true si el registro está abierto. |
| 14 | `lastError` | `JW_SDError lastError()` | Último error (JW_SDError). |
| 15 | `lastErrorString` | `const char * lastErrorString()` | Último error en texto. |
| 16 | `path` | `const char * path()` | Ruta del archivo. |
| 17 | `pendingBytes` | `size_t pendingBytes()` | Bytes en el búfer sin guardar. |
| 18 | `service` | `void service()` | Servicio manual opcional. El runtime JWPLC ya atiende automáticamente los DataLogs registrados mediante jwplcDataLogTickCallback(). |
| 19 | `status` | `JW_SDDataLogStatus status()` | Estado completo del registro. |
| 20 | `write` | `size_t write(const uint8_t * data, size_t size)`<br>`size_t write(const char * text)` | Agrega datos o texto al búfer (no espera a la microSD). |
| 21 | `writeLine` | `size_t writeLine(const char * text)` | Agrega una línea de texto (con salto de línea) al búfer. |

## JWPLCFile (variable del sketch, p. ej. `JWPLCFile x;` → `x.`)

Header `JW_SD.h` · sin #include · 13 funciones en la lista, 1 ocultas.

| # | Función | Firma | Descripción |
|---|---|---|---|
| 1 | `available` | `int available()` | Bytes que quedan por leer. |
| 2 | `close` | `void close()` | Cierra el archivo (guarda lo pendiente). |
| 3 | `flush` | `void flush()` | Guarda en la microSD lo escrito. |
| 4 | `isDirectory` | `bool isDirectory()` | true si es una carpeta. |
| 5 | `name` | `const char * name()` | Nombre del archivo. |
| 6 | `openNextFile` | `JWPLCFile openNextFile()`<br>`JWPLCFile openNextFile(const char * mode)`<br>`JWPLCFile openNextFile(uint8_t mode)` | En una carpeta: abre el siguiente archivo (vacío al terminar). |
| 7 | `peek` | `int peek()` | Mira el siguiente byte sin avanzar. |
| 8 | `position` | `uint32_t position()` | Posición actual en bytes. |
| 9 | `read` | `int read()`<br>`size_t read(uint8_t * buffer, size_t size)` | Lee un byte (o un bloque en buffer); -1 al final. |
| 10 | `rewindDirectory` | `void rewindDirectory()` | En una carpeta: vuelve al primer archivo. |
| 11 | `seek` | `bool seek(uint32_t pos)` | Va a la posición pos (bytes desde el inicio). |
| 12 | `size` | `uint32_t size()` | Tamaño del archivo en bytes. |
| 13 | `write` | `size_t write(uint8_t value)`<br>`size_t write(const uint8_t * buffer, size_t size)` | Escribe bytes en el archivo (también print() y println()). |

Ocultas: `native`.

