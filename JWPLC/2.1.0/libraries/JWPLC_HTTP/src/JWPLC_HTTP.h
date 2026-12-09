// JWPLC_HTTP: GET y POST por HTTP o HTTPS, por cable o WiFi, sin detener el loop.
//
//   #include <JWPLC_HTTP.h>
//
//   void loop()
//   {
//       if (alarmaNueva && !JWPLC_HTTP.busy())
//           JWPLC_HTTP.post("http://192.168.1.10:1880/alarma", "{\"equipo\":\"bomba1\",\"falla\":true}");
//
//       if (JWPLC_HTTP.done())                       // llegó la respuesta (o falló)
//       {
//           Serial.println(JWPLC_HTTP.code());       // 200, 404... o 0 si no hubo respuesta
//           Serial.println(JWPLC_HTTP.response());
//       }
//   }
//
// - get() y post() solo inician la petición: una tarea aparte la manda y espera la respuesta.
//   Una petición a la vez: devuelven false si hay otra en curso (busy()).
// - done() es true una sola vez por petición, cuando terminó (bien o mal). ok() = código 200 a 299.
// - jsonValue("temp") devuelve el valor de la primera clave "temp" que aparezca en la respuesta,
//   como texto ("21.4", "abierto", "true"); jsonNumber() lo da como número. Con puntos se entra a
//   un objeto: jsonValue("current.temperature_2m") busca temperature_2m dentro de "current".
// - HTTPS verifica el certificado con las raíces de Let's Encrypt (como JWPLC_TLS). Otra CA:
//   setCACert(pem); solo para pruebas: setInsecure(). TLS usa ~40 KB de RAM mientras conecta.
// - Respuesta guardada: hasta 4 KB (setMaxResponse, hasta 16 KB). Lo que pasa de ahí se descarta.
// - Sale por la red activa de JWPLC_Red. En JWPLC Sim sale por la PC (HTTPS lo cifra la PC).
#pragma once

#include <Arduino.h>
#include <JWPLC_Red.h>

// Resultado de code() cuando no hubo respuesta HTTP.
const int HTTP_ERROR_NO_NETWORK = -1;  // ninguna red lista o no se pudo conectar
const int HTTP_ERROR_TIMEOUT = -2;     // el servidor no respondió a tiempo
const int HTTP_ERROR_TLS = -3;         // certificado no válido o saludo TLS fallido
const int HTTP_ERROR_URL = -4;         // la dirección no empieza con http:// o https://

const uint8_t HTTP_MAX_HEADERS = 4;

struct JWPLC_HTTPState;

class JWPLC_HTTPClass
{
public:
    // Inicia la petición (no espera). false si hay otra en curso o la URL no sirve.

    /// Inicia una petición GET (no espera). false si hay otra en curso o la URL no sirve.
    bool get(const char url[]);
    /// Inicia una petición GET (no espera). false si hay otra en curso o la URL no sirve.
    bool get(const String &url);
    /// Inicia una petición POST con body (no espera). false si hay otra en curso o la URL no sirve.
    bool post(const char url[], const char body[], const char contentType[] = "application/json");
    /// Inicia una petición POST con body (no espera). false si hay otra en curso o la URL no sirve.
    bool post(const String &url, const String &body, const char contentType[] = "application/json");

    /// Cabeceras extra para las próximas peticiones (por ejemplo "Authorization", "Bearer abc").
    bool setHeader(const char name[], const char value[]);
    /// Quita las cabeceras extra.
    void clearHeaders();
    /// Tiempo máximo para conectar y recibir la respuesta (2 a 60 s; 10 s por defecto).
    void setTimeout(uint32_t ms);
    /// Tamaño máximo de la respuesta que se guarda (bytes).
    void setMaxResponse(uint16_t bytes);
    /// Certificado CA en PEM para HTTPS con verificación (debe seguir existiendo).
    void setCACert(const char pem[]);
    /// HTTPS sin verificar el certificado (solo pruebas).
    void setInsecure();

    /// true mientras la petición está en curso.
    bool busy();
    /// true una vez cuando la petición terminó (bien o mal).
    bool done();
    /// true si la última petición respondió 2xx.
    bool ok();
    /// Código HTTP de la última respuesta (200, 404…); negativo si falló la conexión.
    int code();
    /// Cuerpo de la última respuesta.
    String response();
    /// Valor de la clave key en la respuesta JSON, como texto.
    String jsonValue(const char key[]);
    /// Valor numérico de la clave key en la respuesta JSON.
    float jsonNumber(const char key[]);
    /// Error de la última petición en texto.
    const char *errorString();
    /// Peticiones hechas desde el arranque.
    uint32_t requestCount();

private:
    JWPLC_HTTPState *st();
    bool start(const char url[], const char method[], const char body[], const char contentType[]);
    JWPLC_HTTPState *state_ = nullptr;
};

extern JWPLC_HTTPClass JWPLC_HTTP;
