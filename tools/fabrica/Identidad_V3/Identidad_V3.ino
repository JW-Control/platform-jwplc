// Herramienta de JW Control: graba la identidad de fábrica de una JWPLC Basic v3 (variante, serie y revisiones).
//
// 1. Subir este programa y abrir el monitor serie a 115200.
// 2. GRABAR <serie> <AI> <top> <bottom> <AAAA-MM>     p. ej.  GRABAR JWB3-000123 2 3.0.0 3.0.0 2026-12
//    <AI> = 0, 2 o 4 (entradas analógicas montadas). Se guarda en la NVS («jwid»): se puede corregir grabando de nuevo.
// 3. VER muestra la identidad vigente y de dónde sale (EFUSE, NVS o NINGUNA).
// 4. BORRAR quita la de la NVS (la del eFuse no se puede borrar).
// 5. EFUSE pasa la identidad de la NVS al eFuse del chip. ES IRREVERSIBLE: se graba una sola vez por placa y no se corrige.
//    Pide confirmar escribiendo QUEMAR <serie>. Úsese solo en placas de venta, ya probadas.
// Al subir el programa del cliente la identidad no se borra (la del eFuse tampoco con «Erase All Flash»).

static String linea;
static String serieAQuemar;

static void ver()
{
    Serial.printf("Origen: %s\n", JWPLC_Identity.source().c_str());
    Serial.printf("Nombre: %s\n", JWPLC_Identity.name().c_str());
    Serial.printf("Serie: %s\n", JWPLC_Identity.serial().c_str());
    Serial.printf("AI: %u\n", JWPLC_Identity.analogInputs());
    Serial.printf("Top: %s  Bottom: %s\n", JWPLC_Identity.topRevision().c_str(), JWPLC_Identity.bottomRevision().c_str());
    const JWPLC_IdentityRecord *r = jwplcIdentity();
    if (r)
        Serial.printf("Fabricada: %04u-%02u\n", 2000u + r->year, r->month);
    Serial.printf("eFuse en blanco: %s\n", jwplcIdentityEfuseBlank() ? "SI" : "NO");
    Serial.println("FIN");
}

static bool revision(const String &txt, uint8_t out[3])
{
    unsigned a = 0, b = 0, c = 0;
    if (sscanf(txt.c_str(), "%u.%u.%u", &a, &b, &c) != 3 || a > 255 || b > 255 || c > 255)
        return false;
    out[0] = (uint8_t)a;
    out[1] = (uint8_t)b;
    out[2] = (uint8_t)c;
    return true;
}

static void grabar(const String &args)
{
    char serie[32] = {}, top[16] = {}, bottom[16] = {};
    unsigned ai = 99, anio = 0, mes = 0;
    if (sscanf(args.c_str(), "%31s %u %15s %15s %u-%u", serie, &ai, top, bottom, &anio, &mes) != 6)
    {
        Serial.println("ERROR: formato GRABAR <serie> <AI> <top> <bottom> <AAAA-MM>");
        return;
    }
    JWPLC_IdentityRecord r = {};
    if (strlen(serie) > JWPLC_ID_SERIAL_LEN)
    {
        Serial.printf("ERROR: la serie admite hasta %u caracteres\n", JWPLC_ID_SERIAL_LEN);
        return;
    }
    if (ai != 0 && ai != 2 && ai != 4)
    {
        Serial.println("ERROR: AI debe ser 0, 2 o 4");
        return;
    }
    if (!revision(top, r.top) || !revision(bottom, r.bottom))
    {
        Serial.println("ERROR: revision como 3.0.0");
        return;
    }
    if (anio < 2024 || anio > 2255 || mes < 1 || mes > 12)
    {
        Serial.println("ERROR: fecha como 2026-12");
        return;
    }
    memcpy(r.serial, serie, strlen(serie));
    r.analogInputs = (uint8_t)ai;
    r.year = (uint8_t)(anio - 2000);
    r.month = (uint8_t)mes;
    jwplcIdentitySeal(&r);
    Serial.println(jwplcIdentityWriteNvs(&r) ? "GRABADA EN NVS. Reinicie el equipo para que el package la use." : "ERROR al guardar en la NVS");
    ver();
}

void setup()
{
    Serial.begin(115200);
    Serial.println("Identidad de fabrica JWPLC Basic v3. Comandos: VER, GRABAR, BORRAR, EFUSE");
}

void loop()
{
    while (Serial.available() > 0)
    {
        const char c = (char)Serial.read();
        if (c != '\n' && c != '\r')
        {
            if (linea.length() < 96)
                linea += c;
            continue;
        }
        linea.trim();
        if (linea == "VER")
            ver();
        else if (linea.startsWith("GRABAR "))
            grabar(linea.substring(7));
        else if (linea == "BORRAR")
            Serial.println(jwplcIdentityEraseNvs() ? "BORRADA DE LA NVS" : "ERROR al borrar");
        else if (linea == "EFUSE")
        {
            if (jwplcIdentitySource() != JWPLC_ID_NVS)
                Serial.println("ERROR: primero GRABAR en la NVS y revisar con VER (o el eFuse ya esta grabado)");
            else
            {
                serieAQuemar = JWPLC_Identity.serial();
                Serial.printf("IRREVERSIBLE. Para grabar en eFuse escriba: QUEMAR %s\n", serieAQuemar.c_str());
            }
        }
        else if (linea.startsWith("QUEMAR "))
        {
            if (serieAQuemar.length() == 0 || linea.substring(7) != serieAQuemar)
                Serial.println("ERROR: escriba primero EFUSE y luego QUEMAR con la misma serie");
            else
            {
                const JWPLC_IdentityRecord r = *jwplcIdentity();
                Serial.println(jwplcIdentityBurnEfuse(&r) ? "GRABADA EN EFUSE" : "ERROR: eFuse no estaba en blanco o fallo la escritura");
                serieAQuemar = "";
                ver();
            }
        }
        else if (linea.length() > 0)
            Serial.println("Comandos: VER, GRABAR, BORRAR, EFUSE");
        linea = "";
    }
    delay(5);
}
