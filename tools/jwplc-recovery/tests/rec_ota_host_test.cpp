// Prueba de host de rec_ota: todos los caminos, con cortes de energía en cada guardado y cada copia.
#include <stdio.h>
#include <string.h>

#include <vector>

#include "../JWPLC_Recovery/rec_ota.h"
#include "../JWPLC_Recovery/rec_protocol.h"

using namespace jwrec;
using namespace jwota;

static int fails = 0, checks = 0;
#define CHECK(c)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        checks++;                                                                                                      \
        if (!(c))                                                                                                      \
        {                                                                                                              \
            fails++;                                                                                                   \
            printf("FALLA %s:%d %s\n", __FILE__, __LINE__, #c);                                                        \
        }                                                                                                              \
    } while (0)

struct Corte
{
};

// Placa simulada: NVS, app0 y microSD sobreviven al corte; el corte salta en la operación número `cutAt`.
struct Fake : OtaHost
{
    Record nvs = {};
    bool hasRec = false, sd = true;
    uint8_t app0 = APP0_VALID;
    uint16_t cur = 5;
    uint8_t importSt = ST_OK, newSt = ST_OK, prevSt = ST_OK;
    bool backup = true;
    int op = 0, cutAt = -1, restores = 0;

    void tick()
    {
        if (op++ == cutAt)
            throw Corte();
    }
    bool load(Record &r) override
    {
        r = nvs;
        return hasRec;
    }
    bool save(const Record &r) override
    {
        tick();
        nvs = r;
        tick();
        return true;
    }
    uint8_t app0State() override { return app0; }
    uint16_t currentId() override { return sd ? cur : 0; }
    bool histReady() override { return sd; }
    uint8_t import(const Record &, uint16_t &n, uint16_t &p) override
    {
        tick();
        if (importSt != ST_OK)
            return importSt;
        n = 6;
        p = backup ? 5 : 0;
        return ST_OK;
    }
    uint8_t restore(uint16_t id) override
    {
        restores++;
        tick();
        app0 = APP0_EMPTY;
        cur = 0;
        tick();
        const uint8_t st = id == 6 ? newSt : prevSt;
        if (st == ST_OK)
        {
            app0 = APP0_VALID;
            cur = id;
        }
        tick();
        return st;
    }
    void show(uint8_t) override {}
    void request()
    {
        nvs = Record();
        nvs.magic = OTA_RECORD_MAGIC;
        nvs.stage = STAGE_REQUESTED;
        hasRec = true;
    }
};

int main()
{
    bool cut = false;
    {
        Fake f;
        CHECK(runOta(f, cut) == OTA_NOTHING);
        f.request();
        f.nvs.magic = 1;
        CHECK(runOta(f, cut) == OTA_NOTHING);
    }
    {
        Fake f; // todo bien, y el programa se confirma
        f.request();
        CHECK(runOta(f, cut) == OTA_BOOT && f.cur == 6 && f.nvs.stage == STAGE_TRIAL && f.nvs.prevId == 5);
        CHECK(runOta(f, cut) == OTA_NOTHING); // entrar a la recuperación a mano no repite nada
        f.nvs.stage = STAGE_DONE;
        f.app0 = APP0_ABORTED;
        CHECK(runOta(f, cut) == OTA_NOTHING);
    }
    {
        Fake f; // el nuevo no arranca: vuelve el anterior, una sola vez
        f.request();
        runOta(f, cut);
        f.app0 = APP0_ABORTED;
        CHECK(runOta(f, cut) == OTA_BOOT && f.cur == 5 && f.nvs.stage == STAGE_ROLLED_BACK);
        f.app0 = APP0_ABORTED;
        CHECK(runOta(f, cut) == OTA_NOTHING);
    }
    {
        Fake f; // registro viejo: en app0 hay otro programa que tampoco arrancó
        f.request();
        runOta(f, cut);
        f.cur = 9;
        f.app0 = APP0_ABORTED;
        CHECK(runOta(f, cut) == OTA_NOTHING && f.cur == 9);
    }
    for (uint8_t st : {ST_SHA, ST_IMAGE, ST_SIZE, ST_NOT_FOUND, ST_SD})
    {
        Fake f; // archivo malo: no se toca app0
        f.request();
        f.importSt = st;
        CHECK(runOta(f, cut) == OTA_BOOT && f.cur == 5 && f.restores == 0 && f.nvs.stage == STAGE_FAILED && f.nvs.reason == st);
    }
    {
        Fake f; // sin copia de la anterior no se instala
        f.request();
        f.backup = false;
        CHECK(runOta(f, cut) == OTA_BOOT && f.restores == 0 && f.nvs.stage == STAGE_FAILED);
    }
    {
        Fake f; // sin microSD
        f.request();
        f.sd = false;
        CHECK(runOta(f, cut) == OTA_BOOT && f.restores == 0 && f.nvs.reason == ST_SD);
    }
    {
        Fake f; // falla al escribir la nueva
        f.request();
        f.newSt = ST_FLASH;
        CHECK(runOta(f, cut) == OTA_BOOT && f.cur == 5 && f.nvs.stage == STAGE_ROLLED_BACK && f.nvs.reason == ST_FLASH);
    }
    {
        Fake f; // ni la nueva ni la anterior
        f.request();
        f.newSt = f.prevSt = ST_FLASH;
        CHECK(runOta(f, cut) == OTA_STAY && f.nvs.stage == STAGE_STUCK);
        CHECK(runOta(f, cut) == OTA_NOTHING);
    }
    {
        Fake f; // se corta a media escritura y sacan la microSD; al volver, termina
        f.request();
        f.nvs.stage = STAGE_INSTALLING;
        f.nvs.newId = 6;
        f.nvs.prevId = 5;
        f.app0 = APP0_EMPTY;
        f.cur = 0;
        f.sd = false;
        CHECK(runOta(f, cut) == OTA_STAY && f.nvs.stage == STAGE_INSTALLING);
        f.sd = true;
        CHECK(runOta(f, cut) == OTA_BOOT && f.cur == 6);
        // y si en cambio alguien cargó otro programa mientras tanto, se respeta
        f.nvs.stage = STAGE_INSTALLING;
        f.cur = 9;
        CHECK(runOta(f, cut) == OTA_NOTHING && f.cur == 9 && f.nvs.stage == STAGE_FAILED);
    }
    // Un corte en cualquier punto, y otro corte después: siempre termina con un programa corriendo.
    int combos = 0;
    for (int bad = 0; bad < 2; bad++)
        for (int a = 0; a < 24; a++)
            for (int b = -1; b < 24; b++)
            {
                Fake f;
                f.request();
                if (bad)
                    f.newSt = ST_FLASH;
                const int cuts[2] = {a, b};
                OtaResult r = OTA_NOTHING;
                bool done = false;
                for (int k = 0; k < 8 && !done; k++)
                {
                    f.op = 0;
                    f.cutAt = k < 2 ? cuts[k] : -1;
                    cut = k > 0;
                    try
                    {
                        r = runOta(f, cut);
                        done = true;
                    }
                    catch (Corte &)
                    {
                    }
                }
                combos++;
                const bool good = done && f.app0 == APP0_VALID && f.cur == (bad ? 5 : 6);
                CHECK(good && r == OTA_BOOT);
                if (!good)
                    printf("  bad=%d cortes %d,%d: app0=%u cur=%u etapa=%u r=%d\n", bad, a, b, f.app0, f.cur, f.nvs.stage, r);
            }
    // Lo mismo mientras vuelve a la anterior.
    for (int a = 0; a < 12; a++)
    {
        Fake f;
        f.request();
        cut = false;
        runOta(f, cut);
        f.app0 = APP0_ABORTED;
        OtaResult r = OTA_NOTHING;
        for (int k = 0; k < 3 && r != OTA_BOOT; k++)
        {
            f.op = 0;
            f.cutAt = k == 0 ? a : -1;
            try
            {
                r = runOta(f, k > 0);
            }
            catch (Corte &)
            {
            }
        }
        CHECK(r == OTA_BOOT && f.app0 == APP0_VALID && f.cur == 5);
    }
    {
        Fake f; // cortes sin fin al instalar: a los 3 intentos se vuelve a la anterior
        f.request();
        for (int k = 0; k < 12; k++)
        {
            f.op = 0;
            f.cutAt = f.nvs.stage == STAGE_INSTALLING && f.nvs.tries < OTA_MAX_TRIES ? 3 : -1;
            if (k == 0)
                f.cutAt = 8;
            try
            {
                if (runOta(f, cut) == OTA_BOOT)
                    break;
            }
            catch (Corte &)
            {
            }
        }
        CHECK(f.cur == 5 && f.nvs.stage == STAGE_ROLLED_BACK);
    }
    printf("rec_ota: %d comprobaciones (%d combinaciones de cortes), %d fallas\n", checks, combos, fails);
    return fails != 0;
}
