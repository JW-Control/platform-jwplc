// Pila de las tareas ipc0 e ipc1 de ESP-IDF (v3).
// ESP-IDF las crea con 1024 B y ese valor viene compilado en sus librerías. En placa, a ipc1 le quedaban 84 B libres tras
// registrar las interrupciones de GPIO: una interrupción anidada en ese momento la desbordaba. Con --wrap (boards.txt) la
// creación de tareas pasa por aquí y solo esas dos reciben más pila.
#if defined(JWPLC_BASIC_V3) && !defined(JWSIM)
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define JWPLC_IPC_STACK 2048

BaseType_t __real_xTaskCreatePinnedToCore(TaskFunction_t code, const char *const name, const uint32_t stack, void *const arg,
                                          UBaseType_t priority, TaskHandle_t *const handle, const BaseType_t core);

BaseType_t __wrap_xTaskCreatePinnedToCore(TaskFunction_t code, const char *const name, const uint32_t stack, void *const arg,
                                          UBaseType_t priority, TaskHandle_t *const handle, const BaseType_t core)
{
    const int ipc = name != NULL && (strcmp(name, "ipc0") == 0 || strcmp(name, "ipc1") == 0);
    return __real_xTaskCreatePinnedToCore(code, name, ipc && stack < JWPLC_IPC_STACK ? JWPLC_IPC_STACK : stack, arg, priority,
                                          handle, core);
}
#endif
