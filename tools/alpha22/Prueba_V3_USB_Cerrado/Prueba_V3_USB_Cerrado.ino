/*
  Prueba_V3_USB_Cerrado (JWPLC Basic v3): ¿frena a loop() imprimir cuando nadie tiene abierto el puerto?

  Escribe una línea cada 10 ms y cuenta las vueltas de loop() y su paro máximo en cada segundo. Guarda los últimos 20
  segundos: con el monitor cerrado se siguen llenando. Al recibir «V» los muestra y deja de escribir 3 s, para leerlos.
  Uso: abrir, esperar 10 s, cerrar 15 s, abrir y mandar V. No usa red ni WiFi y no mueve salidas.
*/
static const uint8_t N = 20;
static uint32_t g_vueltas[N], g_max[N], g_n = 0, g_mx = 0, g_prev = 0, g_seg = 0, g_linea = 0, g_callar = 0;
static uint8_t g_i = 0;

void setup() { Serial.begin(115200); g_prev = micros(); g_seg = millis(); }

void loop()
{
    const uint32_t us = micros();
    if (us - g_prev > g_mx) g_mx = us - g_prev;
    g_prev = us;
    g_n++;
    const uint32_t ms = millis();
    if (ms - g_seg >= 1000)
    {
        g_vueltas[g_i] = g_n; g_max[g_i] = g_mx;
        g_i = (g_i + 1) % N;
        g_n = 0; g_mx = 0; g_seg = ms;
    }
    if (ms - g_linea >= 10 && (int32_t)(ms - g_callar) >= 0) { g_linea = ms; Serial.println("dato 1234567890"); }
    if ((g_n & 63) == 0 && Serial.available() > 0 && Serial.read() == 'V')
    {
        for (uint8_t k = 0; k < N; k++)
        {
            const uint8_t j = (g_i + k) % N;
            Serial.printf("CERRADO | hace %u s | v/s=%lu | max=%lu us\n", N - k, (unsigned long)g_vueltas[j], (unsigned long)g_max[j]);
        }
        Serial.println("CERRADO | FIN");
        g_callar = millis() + 3000;
    }
}
