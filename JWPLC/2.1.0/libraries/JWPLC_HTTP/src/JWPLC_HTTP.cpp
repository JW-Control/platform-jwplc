// JWPLC_HTTP: una petición HTTP/1.1 a la vez desde una tarea aparte.
//
// get()/post() copian la petición al estado y despiertan la tarea. La tarea conecta (TCP o TLS por
// JWPLC_Red), manda la petición con Connection: close, lee la respuesta (Content-Length, chunked o
// hasta el cierre) y deja el resultado listo para done()/code()/response().
#include "JWPLC_HTTP.h"

#include <JWPLC_TLS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <string.h>

JWPLC_HTTPClass JWPLC_HTTP;

namespace
{
const size_t URL_MAX = 256;
const size_t BODY_MAX = 4096;
const uint16_t RESPONSE_DEFAULT = 4096;
const uint16_t RESPONSE_LIMIT = 16384;

const uint8_t ST_IDLE = 0;
const uint8_t ST_PENDING = 1; // esperando que la tarea la tome
const uint8_t ST_RUNNING = 2;
const uint8_t ST_DONE = 3;    // lista para done()
} // namespace

struct JWPLC_HTTPState
{
    SemaphoreHandle_t lock = nullptr;
    TaskHandle_t task = nullptr;

    char url[URL_MAX];
    char method[8];
    char body[BODY_MAX];
    size_t bodyLen = 0;
    char contentType[48];
    char headerName[HTTP_MAX_HEADERS][32];
    char headerValue[HTTP_MAX_HEADERS][160];
    uint8_t headerCount = 0;
    uint32_t timeoutMs = 10000;
    uint16_t maxResponse = RESPONSE_DEFAULT;

    JWPLC_TLSClient tlsClient;
    JWPLC_RedClient tcpClient;

    volatile uint8_t phase = ST_IDLE;
    int code = 0;
    char *resp = nullptr; // maxResponse + 1
    size_t respLen = 0;
    char tlsError[32] = "";
    uint32_t requests = 0;

    void take() { xSemaphoreTake(lock, portMAX_DELAY); }
    void give() { xSemaphoreGive(lock); }
};

namespace
{
struct Url
{
    bool tls;
    char host[96];
    uint16_t port;
    const char *path;
};

bool parseUrl(const char *u, Url &out)
{
    if (strncmp(u, "http://", 7) == 0)
    {
        out.tls = false;
        out.port = 80;
        u += 7;
    }
    else if (strncmp(u, "https://", 8) == 0)
    {
        out.tls = true;
        out.port = 443;
        u += 8;
    }
    else
        return false;
    const char *end = u;
    while (*end && *end != '/' && *end != ':' && *end != '?')
        end++;
    const size_t hl = end - u;
    if (hl == 0 || hl >= sizeof(out.host))
        return false;
    memcpy(out.host, u, hl);
    out.host[hl] = '\0';
    if (*end == ':')
    {
        out.port = (uint16_t)atoi(end + 1);
        while (*end && *end != '/' && *end != '?')
            end++;
        if (out.port == 0)
            return false;
    }
    out.path = *end ? end : "/";
    return true;
}

// Lee una línea (sin \r\n). Devuelve false si se acabó el tiempo o se cerró sin datos.
bool readLine(Client *c, char *buf, size_t size, uint32_t deadline)
{
    size_t n = 0;
    while ((int32_t)(millis() - deadline) < 0)
    {
        if (c->available() > 0)
        {
            const int ch = c->read();
            if (ch == '\n')
            {
                if (n > 0 && buf[n - 1] == '\r')
                    n--;
                buf[n] = '\0';
                return true;
            }
            if (ch >= 0 && n < size - 1)
                buf[n++] = (char)ch;
            continue;
        }
        if (!c->connected())
        {
            buf[n] = '\0';
            return n > 0;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
    }
    return false;
}

// Lee hasta n bytes del cuerpo (o hasta el cierre si n < 0) y los agrega a la respuesta.
bool readBody(JWPLC_HTTPState *s, Client *c, long n, uint32_t deadline)
{
    while (n != 0 && (int32_t)(millis() - deadline) < 0)
    {
        const int a = c->available();
        if (a <= 0)
        {
            if (!c->connected())
                return n < 0;
            vTaskDelay(pdMS_TO_TICKS(5));
            continue;
        }
        uint8_t tmp[256];
        size_t want = (size_t)a < sizeof(tmp) ? (size_t)a : sizeof(tmp);
        if (n > 0 && (long)want > n)
            want = (size_t)n;
        const int got = c->read(tmp, want);
        if (got <= 0)
            continue;
        if (n > 0)
            n -= got;
        const size_t room = s->maxResponse - s->respLen;
        const size_t keep = (size_t)got < room ? (size_t)got : room;
        memcpy(s->resp + s->respLen, tmp, keep);
        s->respLen += keep;
        s->resp[s->respLen] = '\0';
    }
    return n <= 0;
}

int doRequest(JWPLC_HTTPState *s)
{
    Url u;
    if (!parseUrl(s->url, u))
        return HTTP_ERROR_URL;
    if (!JWPLC_Red.isReady())
        return HTTP_ERROR_NO_NETWORK;
    Client *c = u.tls ? (Client *)&s->tlsClient : (Client *)&s->tcpClient;
    if (!c->connect(u.host, u.port))
    {
        if (u.tls && s->tlsClient.lastError() != TLS_ERROR_NO_NETWORK)
        {
            strncpy(s->tlsError, s->tlsClient.errorString(), sizeof(s->tlsError) - 1);
            return HTTP_ERROR_TLS;
        }
        return HTTP_ERROR_NO_NETWORK;
    }

    // Petición.
    String head;
    head.reserve(256);
    head += s->method;
    head += ' ';
    head += u.path;
    head += " HTTP/1.1\r\nHost: ";
    head += u.host;
    if ((u.tls && u.port != 443) || (!u.tls && u.port != 80))
    {
        head += ':';
        head += u.port;
    }
    head += "\r\nUser-Agent: JWPLC-Basic\r\nAccept: */*\r\nConnection: close\r\n";
    for (uint8_t i = 0; i < s->headerCount; i++)
    {
        head += s->headerName[i];
        head += ": ";
        head += s->headerValue[i];
        head += "\r\n";
    }
    if (strcmp(s->method, "POST") == 0)
    {
        head += "Content-Type: ";
        head += s->contentType;
        head += "\r\nContent-Length: ";
        head += (unsigned)s->bodyLen;
        head += "\r\n";
    }
    head += "\r\n";
    c->write((const uint8_t *)head.c_str(), head.length());
    size_t off = 0;
    while (off < s->bodyLen)
    {
        const size_t w = c->write((const uint8_t *)s->body + off, s->bodyLen - off > 1024 ? 1024 : s->bodyLen - off);
        if (w == 0)
            break;
        off += w;
    }

    // Respuesta.
    const uint32_t deadline = millis() + s->timeoutMs;
    char line[200];
    if (!readLine(c, line, sizeof(line), deadline))
    {
        c->stop();
        return HTTP_ERROR_TIMEOUT;
    }
    const char *sp = strchr(line, ' ');
    const int code = sp ? atoi(sp + 1) : 0;
    long contentLength = -1;
    bool chunked = false;
    while (readLine(c, line, sizeof(line), deadline))
    {
        if (line[0] == '\0')
            break;
        if (strncasecmp(line, "Content-Length:", 15) == 0)
            contentLength = atol(line + 15);
        else if (strncasecmp(line, "Transfer-Encoding:", 18) == 0 && strstr(line + 18, "chunked") != nullptr)
            chunked = true;
    }
    if (chunked)
    {
        // Trozos: "<tamaño en hex>\r\n<datos>\r\n" ... "0\r\n\r\n".
        while (readLine(c, line, sizeof(line), deadline))
        {
            const long n = strtol(line, nullptr, 16);
            if (n <= 0)
                break;
            if (!readBody(s, c, n, deadline))
                break;
            readLine(c, line, sizeof(line), deadline); // el \r\n tras los datos
        }
    }
    else if (contentLength != 0)
        readBody(s, c, contentLength, deadline);
    c->stop();
    return code > 0 ? code : HTTP_ERROR_TIMEOUT;
}

void httpTask(void *arg)
{
    JWPLC_HTTPState *s = static_cast<JWPLC_HTTPState *>(arg);
    for (;;)
    {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        if (s->phase != ST_PENDING)
            continue;
        s->phase = ST_RUNNING;
        s->respLen = 0;
        s->resp[0] = '\0';
        s->tlsError[0] = '\0';
        const int code = doRequest(s);
        s->take();
        s->code = code;
        s->requests++;
        s->phase = ST_DONE;
        s->give();
    }
}

// Busca "key": y devuelve el valor como texto (sin comillas si era texto).
String findJson(const char *json, const char *key)
{
    if (json == nullptr || key == nullptr || key[0] == '\0')
        return String();
    const size_t kl = strlen(key);
    for (const char *p = strchr(json, '"'); p != nullptr; p = strchr(p + 1, '"'))
    {
        if (strncmp(p + 1, key, kl) != 0 || p[1 + kl] != '"')
            continue;
        const char *q = p + 2 + kl;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
            q++;
        if (*q != ':')
            continue;
        q++;
        while (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n')
            q++;
        String out;
        if (*q == '"')
        {
            for (q++; *q && *q != '"'; q++)
            {
                if (*q == '\\' && q[1])
                {
                    q++;
                    out += *q == 'n' ? '\n' : (*q == 't' ? '\t' : *q);
                }
                else
                    out += *q;
            }
            return out;
        }
        // Número, true/false/null, u objeto/lista (se devuelve tal cual hasta su cierre).
        if (*q == '{' || *q == '[')
        {
            int depth = 0;
            bool inStr = false;
            const char *start = q;
            for (; *q; q++)
            {
                if (inStr)
                {
                    if (*q == '\\' && q[1])
                        q++;
                    else if (*q == '"')
                        inStr = false;
                    continue;
                }
                if (*q == '"')
                    inStr = true;
                else if (*q == '{' || *q == '[')
                    depth++;
                else if (*q == '}' || *q == ']')
                {
                    if (--depth == 0)
                    {
                        q++;
                        break;
                    }
                }
            }
            out.concat(start, q - start);
            return out;
        }
        const char *start = q;
        while (*q && *q != ',' && *q != '}' && *q != ']' && *q != ' ' && *q != '\r' && *q != '\n')
            q++;
        out.concat(start, q - start);
        return out;
    }
    return String();
}
} // namespace

JWPLC_HTTPState *JWPLC_HTTPClass::st()
{
    if (state_ == nullptr)
    {
        state_ = new JWPLC_HTTPState();
        state_->lock = xSemaphoreCreateMutex();
        state_->resp = (char *)malloc(RESPONSE_DEFAULT + 1);
        state_->resp[0] = '\0';
        state_->url[0] = '\0';
    }
    return state_;
}

bool JWPLC_HTTPClass::start(const char url[], const char method[], const char body[], const char contentType[])
{
    if (url == nullptr || strlen(url) >= URL_MAX)
        return false;
    JWPLC_HTTPState *s = st();
    if (s->resp == nullptr)
        return false;
    s->take();
    if (s->phase == ST_PENDING || s->phase == ST_RUNNING)
    {
        s->give();
        return false;
    }
    strcpy(s->url, url);
    strncpy(s->method, method, sizeof(s->method) - 1);
    s->method[sizeof(s->method) - 1] = '\0';
    s->bodyLen = 0;
    if (body != nullptr)
    {
        s->bodyLen = strlen(body);
        if (s->bodyLen > BODY_MAX)
            s->bodyLen = BODY_MAX;
        memcpy(s->body, body, s->bodyLen);
    }
    strncpy(s->contentType, contentType != nullptr ? contentType : "application/json", sizeof(s->contentType) - 1);
    s->contentType[sizeof(s->contentType) - 1] = '\0';
    s->phase = ST_PENDING;
    s->give();
    if (s->task == nullptr)
        xTaskCreatePinnedToCore(httpTask, "jwplc_http", 8192, s, 1, &s->task, JWPLC_NETWORK_CORE);
    xTaskNotifyGive(s->task);
    return true;
}

bool JWPLC_HTTPClass::get(const char url[])
{
    return start(url, "GET", nullptr, nullptr);
}

bool JWPLC_HTTPClass::get(const String &url)
{
    return get(url.c_str());
}

bool JWPLC_HTTPClass::post(const char url[], const char body[], const char contentType[])
{
    return start(url, "POST", body != nullptr ? body : "", contentType);
}

bool JWPLC_HTTPClass::post(const String &url, const String &body, const char contentType[])
{
    return post(url.c_str(), body.c_str(), contentType);
}

bool JWPLC_HTTPClass::setHeader(const char name[], const char value[])
{
    if (name == nullptr || name[0] == '\0' || value == nullptr)
        return false;
    JWPLC_HTTPState *s = st();
    s->take();
    int i = -1;
    for (uint8_t k = 0; k < s->headerCount; k++)
        if (strcasecmp(s->headerName[k], name) == 0)
            i = k;
    if (i < 0 && s->headerCount < HTTP_MAX_HEADERS)
        i = s->headerCount++;
    if (i >= 0)
    {
        strncpy(s->headerName[i], name, sizeof(s->headerName[i]) - 1);
        s->headerName[i][sizeof(s->headerName[i]) - 1] = '\0';
        strncpy(s->headerValue[i], value, sizeof(s->headerValue[i]) - 1);
        s->headerValue[i][sizeof(s->headerValue[i]) - 1] = '\0';
    }
    s->give();
    return i >= 0;
}

void JWPLC_HTTPClass::clearHeaders()
{
    JWPLC_HTTPState *s = st();
    s->take();
    s->headerCount = 0;
    s->give();
}

void JWPLC_HTTPClass::setTimeout(uint32_t ms)
{
    if (ms < 2000)
        ms = 2000;
    if (ms > 60000)
        ms = 60000;
    st()->timeoutMs = ms;
}

void JWPLC_HTTPClass::setMaxResponse(uint16_t bytes)
{
    if (bytes < 256)
        bytes = 256;
    if (bytes > RESPONSE_LIMIT)
        bytes = RESPONSE_LIMIT;
    JWPLC_HTTPState *s = st();
    s->take();
    if (s->phase != ST_PENDING && s->phase != ST_RUNNING)
    {
        char *r = (char *)realloc(s->resp, bytes + 1);
        if (r != nullptr)
        {
            s->resp = r;
            s->maxResponse = bytes;
            s->respLen = 0;
            s->resp[0] = '\0';
        }
    }
    s->give();
}

void JWPLC_HTTPClass::setCACert(const char pem[])
{
    st()->tlsClient.setCACert(pem);
}

void JWPLC_HTTPClass::setInsecure()
{
    st()->tlsClient.setInsecure();
}

bool JWPLC_HTTPClass::busy()
{
    return state_ != nullptr && (state_->phase == ST_PENDING || state_->phase == ST_RUNNING);
}

bool JWPLC_HTTPClass::done()
{
    JWPLC_HTTPState *s = state_;
    if (s == nullptr || s->phase != ST_DONE)
        return false;
    s->take();
    const bool d = s->phase == ST_DONE;
    if (d)
        s->phase = ST_IDLE;
    s->give();
    return d;
}

bool JWPLC_HTTPClass::ok()
{
    const int c = code();
    return c >= 200 && c < 300;
}

int JWPLC_HTTPClass::code()
{
    return state_ != nullptr ? state_->code : 0;
}

String JWPLC_HTTPClass::response()
{
    if (state_ == nullptr || busy())
        return String();
    return String(state_->resp);
}

String JWPLC_HTTPClass::jsonValue(const char key[])
{
    if (state_ == nullptr || busy() || key == nullptr)
        return String();
    // Ruta con puntos: "current.temperature_2m" busca temperature_2m dentro del objeto current.
    String scope;
    const char *json = state_->resp;
    const char *k = key;
    for (const char *dot = strchr(k, '.'); dot != nullptr; dot = strchr(k, '.'))
    {
        const String part = String(k).substring(0, dot - k);
        scope = findJson(json, part.c_str());
        if (scope.length() == 0)
            return String();
        json = scope.c_str();
        k = dot + 1;
    }
    return findJson(json, k);
}

float JWPLC_HTTPClass::jsonNumber(const char key[])
{
    return jsonValue(key).toFloat();
}

const char *JWPLC_HTTPClass::errorString()
{
    const int c = code();
    if (c >= 200 && c < 300)
        return "OK";
    switch (c)
    {
    case 0:
        return "SIN PETICION";
    case HTTP_ERROR_NO_NETWORK:
        return "SIN RED";
    case HTTP_ERROR_TIMEOUT:
        return "SIN RESPUESTA";
    case HTTP_ERROR_TLS:
        return state_ != nullptr && state_->tlsError[0] ? state_->tlsError : "ERROR TLS";
    case HTTP_ERROR_URL:
        return "URL NO VALIDA";
    default:
        return "ERROR DEL SERVIDOR";
    }
}

uint32_t JWPLC_HTTPClass::requestCount()
{
    return state_ != nullptr ? state_->requests : 0;
}
