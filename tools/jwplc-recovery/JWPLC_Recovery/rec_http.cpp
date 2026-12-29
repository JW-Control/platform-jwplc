#include "rec_http.h"

#include <stdio.h>
#include <string.h>

namespace jwrec
{

namespace
{
char lower(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

// Valor de la cabecera `name` (en minúsculas y con «:») o nullptr si la línea es otra.
const char *headerValue(const char *line, const char *name)
{
    for (; *name != '\0'; ++name, ++line)
        if (lower(*line) != *name)
            return nullptr;
    while (*line == ' ' || *line == '\t')
        ++line;
    return line;
}

bool isIpHost(const char *v)
{
    uint8_t dots = 0;
    if (*v == '\0')
        return false;
    for (; *v != '\0' && *v != ':'; ++v)
    {
        if (*v == '.')
            ++dots;
        else if (*v < '0' || *v > '9')
            return false;
    }
    return dots == 3;
}
} // namespace

void WebRequest::begin(uint32_t ip)
{
    *this = WebRequest();
    _ip = ip;
}

bool WebRequest::finish(uint16_t status)
{
    _status = status;
    if (status != 200)
        _route = ROUTE_ERROR;
    _done = true;
    return true;
}

// Una línea de la cabecera, ya sin CR LF. true si el pedido terminó.
bool WebRequest::onLine()
{
    _line[_lineLen] = '\0';
    if (_first)
    {
        _first = false;
        _post = strncmp(_line, "POST ", 5) == 0;
        if (!_post && strncmp(_line, "GET ", 4) != 0)
            return finish(405);
        char *path = _line + (_post ? 5 : 4);
        path[strcspn(path, " ?")] = '\0';
        if (!_post && strcmp(path, "/") == 0)
            _route = ROUTE_PAGE;
        else if (!_post && strcmp(path, "/info") == 0)
            _route = ROUTE_INFO;
        else if (_post && strcmp(path, "/api") == 0)
            _route = ROUTE_API;
        else
            return finish(404);
        return false;
    }
    if (_lineLen > 0)
    {
        if (const char *v = headerValue(_line, "host:"))
            _host = isIpHost(v);
        else if (headerValue(_line, "x-jwplc:") != nullptr)
            _token = true;
        else if (const char *n = headerValue(_line, "content-length:"))
        {
            _bodyLeft = 0;
            for (; *n >= '0' && *n <= '9'; ++n)
            {
                _bodyLeft = _bodyLeft * 10 + (uint32_t)(*n - '0');
                if (_bodyLeft > WEB_MAX_BODY)
                    return finish(413);
            }
        }
        return false;
    }
    if (!_host)
        return finish(403);
    if (_route != ROUTE_API)
        return finish(200);
    if (!_token)
        return finish(403);
    if (_bodyLeft == 0)
        return finish(400);
    _body = true;
    return false;
}

void WebRequest::onFrame(Protocol &proto)
{
    const size_t n = proto.handle(_frame + 2, (size_t)(_frameLen - 2), _ip, _resp, sizeof(_resp), true);
    _respLen = n;
    _frameLen = 0;
    if (n < 2 || _resp[1] != ST_OK)
        _stop = true;
}

bool WebRequest::feed(Protocol &proto, const uint8_t *data, size_t len)
{
    for (size_t i = 0; i < len && !_done; ++i)
    {
        const uint8_t c = data[i];
        if (!_body)
        {
            if (++_headLen > WEB_MAX_HEAD)
                return finish(431);
            if (c == '\n')
            {
                if (onLine())
                    return true;
                _lineLen = 0;
            }
            else if (c != '\r' && _lineLen < sizeof(_line) - 1)
                _line[_lineLen++] = (char)c; // lo que no cabe se descarta: ninguna cabecera usada es tan larga
            continue;
        }
        --_bodyLeft;
        if (!_stop)
        {
            _frame[_frameLen++] = c;
            if (_frameLen == 2 && (be16(_frame) == 0 || be16(_frame) > MAX_PDU))
                return finish(400);
            if (_frameLen > 2 && _frameLen == 2 + be16(_frame))
                onFrame(proto);
        }
        if (_bodyLeft == 0)
            return finish(_frameLen == 0 && _respLen > 0 ? 200 : 400);
    }
    return _done;
}

size_t webHead(char *out, size_t cap, uint16_t status, const char *type, size_t bodyLen, bool gzip)
{
    const int n = snprintf(out, cap,
                           "HTTP/1.1 %u %s\r\nContent-Type: %s\r\nContent-Length: %u\r\n%sCache-Control: no-store\r\n"
                           "X-Frame-Options: DENY\r\nConnection: close\r\n\r\n",
                           (unsigned)status, status == 200 ? "OK" : "Error", type, (unsigned)bodyLen,
                           gzip ? "Content-Encoding: gzip\r\n" : "");
    return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}

} // namespace jwrec
