// Pila libre mínima de cada tarea del package, cada 5 s por el monitor serie. Menos de 1024 B: revisar esa tarea.
// La caída de A22-16 salía al dibujar la primera IDLE, justo después de setup(): si llega a imprimir, ya la pasó.
const char TAREAS[][16] = {"loopTask", "loop1Task", "jwplcSystemTask", "jwplcTFT", "jwplcSD", "jwplcDI", "jwplcBtnScan", "ipc0", "ipc1", "esp_timer"};
uint32_t ultimo = 0;

void setup()
{
    Serial.begin(115200);
}

void loop()
{
    if (millis() - ultimo < 5000)
    {
        return;
    }
    ultimo = millis();
    Serial.printf("--- %lu s, reinicio %d\n", (unsigned long)(ultimo / 1000), (int)esp_reset_reason());
    for (const char *nombre : TAREAS)
    {
        TaskHandle_t t = xTaskGetHandle(nombre);
        if (t != NULL)
        {
            const unsigned libre = uxTaskGetStackHighWaterMark(t);
            Serial.printf("%-16s %5u B libres%s\n", nombre, libre, libre < 1024 ? "  <-- poco" : "");
        }
    }
}
