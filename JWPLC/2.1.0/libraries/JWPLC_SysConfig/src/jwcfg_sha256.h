// SHA-256 portable (FIPS 180-4) para JWPLC_SysConfig (copia de JWPLC_Recovery/rec_sha256). Sin dependencias: se compila igual en la placa y en la PC
// (pruebas de host). 500 KB en el ESP32 a 240 MHz tardan ~60 ms, lo que no pesa frente a la escritura en flash.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace jwcfg
{

class Sha256
{
public:
    Sha256() { reset(); }
    void reset();
    void update(const uint8_t *data, size_t len);
    void finish(uint8_t out[32]);

private:
    void block(const uint8_t *p);

    uint32_t _h[8];
    uint8_t _buf[64];
    uint64_t _bits;
    size_t _used;
};

} // namespace jwcfg
