#include "rec_ota.h"

#include "rec_protocol.h"

namespace jwrec
{
using namespace jwota;

namespace
{
OtaResult finish(OtaHost &h, Record &r, uint8_t stage, uint8_t reason, OtaResult result)
{
    r.stage = stage;
    r.reason = reason;
    r.tries = 0;
    r.boot = result == OTA_BOOT;
    (void)h.save(r);
    return result;
}

// La versión nueva no sirvió: se pone la anterior.
OtaResult rollback(OtaHost &h, Record &r, uint8_t reason)
{
    if (r.stage != STAGE_RETURNING)
        r.tries = 0;
    r.stage = STAGE_RETURNING;
    r.reason = reason;
    if (r.tries >= OTA_MAX_TRIES)
        return finish(h, r, STAGE_STUCK, reason, OTA_STAY);
    r.tries++;
    (void)h.save(r);
    h.show(STAGE_ROLLED_BACK);
    if (r.prevId != 0 && h.restore(r.prevId) == ST_OK)
        return finish(h, r, STAGE_ROLLED_BACK, reason, OTA_BOOT);
    return finish(h, r, STAGE_STUCK, reason, OTA_STAY);
}

OtaResult install(OtaHost &h, Record &r)
{
    if (!h.histReady())
    {
        // La microSD no monta. Si app0 sigue entero (el corte llegó antes de borrar), se arranca. Si no, el registro
        // queda igual: al volver la microSD, el siguiente arranque termina la instalación.
        return h.app0State() == APP0_VALID ? finish(h, r, STAGE_FAILED, ST_SD, OTA_BOOT) : OTA_STAY;
    }
    if (h.app0State() == APP0_VALID)
    {
        if (h.currentId() == r.newId) // el corte llegó con la copia ya terminada
            return finish(h, r, STAGE_TRIAL, ST_OK, OTA_BOOT);
        if (h.currentId() != r.prevId) // alguien cargó otro programa desde la recuperación: el pedido ya no vale
            return finish(h, r, STAGE_FAILED, ST_REJECTED, OTA_NOTHING);
    }
    if (r.tries >= OTA_MAX_TRIES)
        return rollback(h, r, ST_FLASH);
    r.tries++;
    (void)h.save(r);
    h.show(STAGE_INSTALLING);
    const uint8_t st = h.restore(r.newId);
    if (st != ST_OK)
        return rollback(h, r, st);
    return finish(h, r, STAGE_TRIAL, ST_OK, OTA_BOOT);
}
} // namespace

OtaResult runOta(OtaHost &h, bool powerCut)
{
    Record r;
    if (!h.load(r) || r.magic != OTA_RECORD_MAGIC)
        return OTA_NOTHING;
    if (r.boot != 0)
    {
        // Todo quedó hecho y la energía se cortó antes de elegir app0 para arrancar.
        if (powerCut && h.app0State() == APP0_VALID)
            return OTA_BOOT;
        r.boot = 0;
        (void)h.save(r);
    }
    if (r.stage == STAGE_REQUESTED)
    {
        if (r.tries >= OTA_MAX_TRIES)
            return finish(h, r, STAGE_FAILED, ST_FLASH, OTA_BOOT);
        r.tries++;
        if (!h.save(r)) // sin NVS no se puede contar ni volver atrás
            return OTA_BOOT;
        h.show(STAGE_REQUESTED);
        uint8_t st = h.histReady() ? (uint8_t)ST_OK : (uint8_t)ST_SD;
        uint16_t newId = 0;
        uint16_t prevId = 0;
        if (st == ST_OK)
            st = h.import(r, newId, prevId);
        if (st == ST_OK && (newId == 0 || prevId == 0))
            st = ST_SD; // sin copia de la anterior no se instala: no habría a qué volver
        if (st != ST_OK)
            return finish(h, r, STAGE_FAILED, st, OTA_BOOT);
        r.newId = newId;
        r.prevId = prevId;
        r.stage = STAGE_INSTALLING;
        r.tries = 0;
        if (!h.save(r))
            return OTA_BOOT;
        return install(h, r);
    }
    if (r.stage == STAGE_INSTALLING)
        return install(h, r);
    // El programa nuevo se reinició antes de confirmarse. Si app0 ya es otra versión, este registro es viejo.
    if (r.stage == STAGE_TRIAL && h.app0State() == APP0_ABORTED && h.currentId() == r.newId)
        return h.histReady() ? rollback(h, r, ST_IMAGE) : OTA_STAY;
    if (r.stage == STAGE_RETURNING)
    {
        if (h.app0State() == APP0_VALID && h.currentId() == r.prevId) // el corte llegó con la anterior ya copiada
            return finish(h, r, STAGE_ROLLED_BACK, r.reason, OTA_BOOT);
        if (h.app0State() == APP0_VALID && h.histReady() && h.currentId() != r.newId) // cargaron otro programa
            return finish(h, r, STAGE_FAILED, ST_REJECTED, OTA_NOTHING);
        return h.histReady() ? rollback(h, r, r.reason) : OTA_STAY;
    }
    return OTA_NOTHING;
}

} // namespace jwrec
