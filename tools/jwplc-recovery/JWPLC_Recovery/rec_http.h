// Página web de JWPLC_Recovery (A22-7). C++ puro, como rec_protocol: se prueba en la PC.
//
//   GET  /      la página (rec_page.h, comprimida)
//   GET  /info  placa, red y si pide PIN (JSON)
//   POST /api   una o más PDU de rec_protocol, cada una con su largo delante (2 bytes, big-endian). Responde la última.
//               Se detiene en la primera que no dé ST_OK: así 60 BLOQUES viajan en un solo pedido.
//
// La página no tiene lógica propia en la placa: usa el mismo protocolo que el editor, con `web = true` (reglas de PIN y OK
// en rec_protocol.h). Otra página abierta en el navegador no puede usar /api: se exige la cabecera X-JWPLC (que obliga a
// un permiso CORS que aquí no se da) y que el Host sea una dirección IP.
#pragma once

#include "rec_protocol.h"

namespace jwrec
{

constexpr uint32_t WEB_MAX_BODY = 32768;
constexpr uint32_t WEB_MAX_HEAD = 8192;

class WebRequest
{
public:
    enum Route : uint8_t
    {
        ROUTE_ERROR = 0, // responder status() sin cuerpo
        ROUTE_PAGE,
        ROUTE_INFO,
        ROUTE_API, // el cuerpo de la respuesta está en reply()
    };

    void begin(uint32_t ip);
    // Consume lo recibido. true cuando el pedido está completo (o es inválido) y hay que responder.
    bool feed(Protocol &proto, const uint8_t *data, size_t len);

    Route route() const { return _route; }
    uint16_t status() const { return _status; }
    const uint8_t *reply() const { return _resp; }
    size_t replyLen() const { return _respLen; }

private:
    bool onLine();
    bool finish(uint16_t status);
    void onFrame(Protocol &proto);

    uint32_t _ip = 0;
    bool _body = false;
    bool _first = true;
    bool _post = false;
    bool _token = false;
    bool _host = false;
    bool _stop = false; // una PDU no dio OK: el resto del pedido se ignora
    bool _done = false;
    Route _route = ROUTE_ERROR;
    uint16_t _status = 0;
    uint32_t _headLen = 0;
    uint32_t _bodyLeft = 0;
    char _line[96];
    uint8_t _lineLen = 0;
    uint8_t _frame[2 + MAX_PDU];
    uint16_t _frameLen = 0;
    uint8_t _resp[MAX_PDU + 8];
    size_t _respLen = 0;
};

// Cabecera de la respuesta. Devuelve su largo. gzip: el cuerpo es la página comprimida.
size_t webHead(char *out, size_t cap, uint16_t status, const char *type, size_t bodyLen, bool gzip);

} // namespace jwrec
