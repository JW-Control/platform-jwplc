// Herramienta de JW Control: graba la identidad de fábrica de una JWPLC Basic v3 en la NVS («jwid»).
// La usa el grabador de JW Control (repo privado jwplc-production); también se puede usar a mano con el monitor serie a 115200.
//
//   GRABAR top=Bv3-0001 bottom=Bv3-0009 ai=0 rtop=3.0.0 rbot=3.0.0 fab=2026-12 venta=2026-12-29
//       top   serie de la placa Top = serie del equipo (obligatoria, hasta 12 caracteres)
//       bottom serie de la placa Bottom instalada (puede faltar)
//       ai    entradas analógicas montadas: 0, 2 o 4
//       rtop / rbot  revisión de cada placa;  fab  año-mes de fabricación;  venta  fecha de venta (o «-» si no se vendió)
//     Los campos que falten se conservan de la identidad grabada antes (útil para cambiar solo la Bottom o la variante).
//   VER     identidad vigente en texto
//   ID?     identidad en una línea para el grabador:  ID {"src":"NVS","top":"Bv3-0001",...,"mac":"AA:BB:..."}
//   BORRAR  quita la identidad (la placa vuelve a portarse como sin identidad: 4 AI)
//
// Calibración de las entradas analógicas (para el registro de equipos):
//   FABRICA  la calibración hecha en CONFIG (ESC + OK 3 s › AJUSTES DEL PLC › ENTRADAS ANALOGICAS › CALIBRAR) pasa a ser la de fábrica
//   CAL?     una línea por tabla guardada:  CAL {"ch":0,"tipo":"V","tabla":"fabrica","shunt":500,"mask":63,"real":[...],"raw":[...]}
//            y al final «CAL FIN». real = mV o µA reales; raw = µV que midió el ADC.
//   CALFAB ch=0 tipo=V shunt=500 mask=63 real=0,2000,... raw=...   devuelve a la placa una tabla de fábrica del registro
// Al subir el programa del cliente la identidad no se borra. Sí la borraría un borrado completo de la flash.

static String linea;

static String mac()
{
    const uint64_t m = ESP.getEfuseMac();
    char s[18];
    snprintf(s, sizeof(s), "%02X:%02X:%02X:%02X:%02X:%02X", (uint8_t)(m), (uint8_t)(m >> 8), (uint8_t)(m >> 16),
             (uint8_t)(m >> 24), (uint8_t)(m >> 32), (uint8_t)(m >> 40));
    return String(s);
}

static void idLinea()
{
    Serial.printf("ID {\"src\":\"%s\",\"top\":\"%s\",\"bottom\":\"%s\",\"ai\":%u,\"rtop\":\"%s\",\"rbot\":\"%s\","
                  "\"fab\":\"%s\",\"venta\":\"%s\",\"nombre\":\"%s\",\"mac\":\"%s\"}\n",
                  JWPLC_Identity.source().c_str(), JWPLC_Identity.serial().c_str(), JWPLC_Identity.bottomSerial().c_str(),
                  JWPLC_Identity.analogInputs(), JWPLC_Identity.topRevision().c_str(),
                  JWPLC_Identity.bottomRevision().c_str(), JWPLC_Identity.fabrication().c_str(),
                  JWPLC_Identity.saleDate().c_str(), JWPLC_Identity.name().c_str(), mac().c_str());
}

static void ver()
{
    Serial.printf("Origen: %s\n", JWPLC_Identity.source().c_str());
    Serial.printf("Nombre: %s\n", JWPLC_Identity.name().c_str());
    Serial.printf("Serie (Top): %s   Bottom: %s\n", JWPLC_Identity.serial().c_str(), JWPLC_Identity.bottomSerial().c_str());
    Serial.printf("AI: %u\n", JWPLC_Identity.analogInputs());
    Serial.printf("Revision Top: %s   Bottom: %s\n", JWPLC_Identity.topRevision().c_str(),
                  JWPLC_Identity.bottomRevision().c_str());
    Serial.printf("Fabricada: %s   Venta: %s\n", JWPLC_Identity.fabrication().c_str(), JWPLC_Identity.saleDate().c_str());
    Serial.printf("MAC: %s\n", mac().c_str());
    idLinea();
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

static bool serie(const String &txt, char out[JWPLC_ID_SERIAL_LEN])
{
    if (txt.length() > JWPLC_ID_SERIAL_LEN)
        return false;
    for (size_t i = 0; i < txt.length(); ++i)
        if (txt[i] <= ' ' || txt[i] == '"' || txt[i] == '\\' || txt[i] > '~')
            return false;
    memset(out, 0, JWPLC_ID_SERIAL_LEN);
    memcpy(out, txt.c_str(), txt.length());
    return true;
}

// Devuelve "" si todo bien o el motivo del error.
static String aplicar(const String &clave, const String &valor, JWPLC_IdentityRecord &r)
{
    if (clave == "top")
        return serie(valor, r.topSerial) && valor.length() > 0 ? "" : "top: hasta 12 caracteres sin espacios";
    if (clave == "bottom")
        return serie(valor == "-" ? String() : valor, r.bottomSerial) ? "" : "bottom: hasta 12 caracteres sin espacios";
    if (clave == "ai")
    {
        if (valor != "0" && valor != "2" && valor != "4")
            return "ai: 0, 2 o 4";
        r.analogInputs = (uint8_t)valor.toInt();
        return "";
    }
    if (clave == "rtop")
        return revision(valor, r.top) ? "" : "rtop: como 3.0.0";
    if (clave == "rbot")
        return revision(valor, r.bottom) ? "" : "rbot: como 3.0.0";
    if (clave == "fab")
    {
        unsigned a = 0, m = 0;
        if (sscanf(valor.c_str(), "%u-%u", &a, &m) != 2 || a < 2024 || a > 2255 || m < 1 || m > 12)
            return "fab: como 2026-12";
        r.fabYear = (uint8_t)(a - 2000);
        r.fabMonth = (uint8_t)m;
        return "";
    }
    if (clave == "venta")
    {
        if (valor == "-")
        {
            r.saleYear = r.saleMonth = r.saleDay = 0;
            return "";
        }
        unsigned a = 0, m = 0, d = 0;
        if (sscanf(valor.c_str(), "%u-%u-%u", &a, &m, &d) != 3 || a < 2024 || a > 2255 || m < 1 || m > 12 || d < 1 ||
            d > 31)
            return "venta: como 2026-12-29 o -";
        r.saleYear = (uint8_t)(a - 2000);
        r.saleMonth = (uint8_t)m;
        r.saleDay = (uint8_t)d;
        return "";
    }
    return "campo desconocido: " + clave;
}

static void grabar(String args)
{
    JWPLC_IdentityRecord r = {};
    const JWPLC_IdentityRecord *antes = jwplcIdentity();
    if (antes)
        r = *antes;
    args.trim();
    while (args.length() > 0)
    {
        int esp = args.indexOf(' ');
        String par = esp < 0 ? args : args.substring(0, esp);
        args = esp < 0 ? String() : args.substring(esp + 1);
        args.trim();
        const int igual = par.indexOf('=');
        if (igual <= 0)
        {
            Serial.println("ERROR formato clave=valor: " + par);
            return;
        }
        const String error = aplicar(par.substring(0, igual), par.substring(igual + 1), r);
        if (error.length() > 0)
        {
            Serial.println("ERROR " + error);
            return;
        }
    }
    if (r.topSerial[0] == '\0' || r.fabMonth == 0 || r.top[0] == 0 || r.bottom[0] == 0)
    {
        Serial.println("ERROR faltan datos: top, rtop, rbot y fab son obligatorios la primera vez");
        return;
    }
    if (r.analogInputs != 0 && r.analogInputs != 2 && r.analogInputs != 4)
        r.analogInputs = 0;
    jwplcIdentitySeal(&r);
    Serial.println(jwplcIdentityWriteNvs(&r) ? "OK GRABADA" : "ERROR al guardar en la NVS");
    idLinea();
}


static const char *const TIPO[] = {"V", "mA"};

static void calLinea(uint8_t ch, uint8_t k, bool fab)
{
    JWPLC_AICalTable t;
    if (!jwplcAnalogCalGetStored(ch, k, fab, &t))
        return;
    Serial.printf("CAL {\"ch\":%u,\"tipo\":\"%s\",\"tabla\":\"%s\",\"shunt\":%u,\"mask\":%u,\"real\":[", ch, TIPO[k],
                  fab ? "fabrica" : "usuario", t.shunt, t.mask);
    for (uint8_t i = 0; i < JWPLC_AI_CAL_POINTS; ++i)
        Serial.printf(i ? ",%ld" : "%ld", (long)t.real[i]);
    Serial.print("],\"raw\":[");
    for (uint8_t i = 0; i < JWPLC_AI_CAL_POINTS; ++i)
        Serial.printf(i ? ",%ld" : "%ld", (long)t.raw[i]);
    Serial.println("]}");
}

static void calibracion()
{
    for (uint8_t c = 0; c < JWPLC_AI_CHANNELS; ++c)
        for (uint8_t k = 0; k < 2; ++k)
        {
            calLinea(c, k, true);
            calLinea(c, k, false);
        }
    Serial.println("CAL FIN");
}

static bool lista(const String &txt, int32_t out[JWPLC_AI_CAL_POINTS])
{
    int desde = 0;
    for (uint8_t i = 0; i < JWPLC_AI_CAL_POINTS; ++i)
    {
        const int coma = txt.indexOf(',', desde);
        const String v = coma < 0 ? txt.substring(desde) : txt.substring(desde, coma);
        if (v.length() == 0)
            return false;
        out[i] = (int32_t)strtol(v.c_str(), nullptr, 10);
        if (coma < 0)
            return i == JWPLC_AI_CAL_POINTS - 1;
        desde = coma + 1;
    }
    return false;
}

static void calFab(String args)
{
    JWPLC_AICalTable t = {};
    int ch = -1, k = -1;
    bool real = false, raw = false;
    args.trim();
    while (args.length() > 0)
    {
        const int esp = args.indexOf(' ');
        const String par = esp < 0 ? args : args.substring(0, esp);
        args = esp < 0 ? String() : args.substring(esp + 1);
        args.trim();
        const int igual = par.indexOf('=');
        const String c = par.substring(0, igual), v = par.substring(igual + 1);
        if (c == "ch")
            ch = v.toInt();
        else if (c == "tipo")
            k = v == "V" ? 0 : (v == "mA" ? 1 : -1);
        else if (c == "shunt")
            t.shunt = (uint16_t)v.toInt();
        else if (c == "mask")
            t.mask = (uint8_t)v.toInt();
        else if (c == "real")
            real = lista(v, t.real);
        else if (c == "raw")
            raw = lista(v, t.raw);
    }
    if (ch < 0 || ch >= JWPLC_AI_CHANNELS || k < 0 || !real || !raw)
    {
        Serial.println("ERROR formato CALFAB ch= tipo=V|mA shunt= mask= real=6 valores raw=6 valores");
        return;
    }
    Serial.println(jwplcAnalogCalWriteFactory((uint8_t)ch, (uint8_t)k, &t) ? "OK CALFAB"
                                                                           : "ERROR tabla invalida o fallo la NVS");
}

void setup()
{
    Serial.begin(115200);
    Serial.println("Identidad de fabrica JWPLC Basic v3. Comandos: VER, ID?, GRABAR clave=valor..., BORRAR, CAL?, FABRICA, CALFAB");
}

void loop()
{
    while (Serial.available() > 0)
    {
        const char c = (char)Serial.read();
        if (c != '\n' && c != '\r')
        {
            if (linea.length() < 240)
                linea += c;
            continue;
        }
        linea.trim();
        if (linea == "VER")
            ver();
        else if (linea == "ID?")
            idLinea();
        else if (linea.startsWith("GRABAR "))
            grabar(linea.substring(7));
        else if (linea == "CAL?")
            calibracion();
        else if (linea.startsWith("CALFAB "))
            calFab(linea.substring(7));
        else if (linea == "FABRICA")
        {
            Serial.println(jwplcAnalogCalSetFactory() ? "OK FABRICA" : "ERROR calibre y guarde en CONFIG primero");
            calibracion();
        }
        else if (linea == "BORRAR")
        {
            Serial.println(jwplcIdentityEraseNvs() ? "OK BORRADA" : "ERROR al borrar");
            idLinea();
        }
        else if (linea.length() > 0)
            Serial.println("Comandos: VER, ID?, GRABAR clave=valor..., BORRAR, CAL?, FABRICA, CALFAB");
        linea = "";
    }
    delay(5);
}
