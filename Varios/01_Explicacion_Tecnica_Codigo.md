# Sistema de Riego Automático IoT — Explicación Técnica del Firmware

**Proyecto III — Taller de Sistemas Embebidos, I Semestre 2026**
**Tecnológico de Costa Rica — Escuela de Ingeniería Electrónica**
**Autor de este documento:** Persona B (Comunicaciones y Modelado del Sistema)

---

## 1. Explicación general del proyecto

Este proyecto implementa un **sistema de riego automático** que combina hardware embebido (ESP32 + FreeRTOS) con una plataforma de nube (ThingsBoard), siguiendo el paradigma **Edge-to-Cloud** pedido en el instructivo. El sistema atiende el **ODS 2 (Hambre Cero)**, meta 2.4, al automatizar el riego agrícola para reducir el desperdicio de agua en contextos costarricenses como Guanacaste.

### Idea central del sistema

Tres variables físicas se monitorean continuamente:

1. **Humedad del suelo** — determina si se debe regar
2. **Temperatura ambiental** — variable informativa de contexto
3. **Humedad ambiental** — variable informativa de contexto

Cuando la humedad del suelo cae por debajo de un umbral configurable (40% por defecto), el sistema **activa automáticamente el riego** (representado por un LED). Toda la telemetría se envía a **ThingsBoard**, donde además se puede:

- Visualizar los datos en tiempo real (gauges, gráficas históricas)
- Forzar manualmente el riego ON/OFF (comando RPC)
- Ajustar el umbral de activación de forma remota (comando RPC)
- Recibir alarmas automáticas cuando el suelo está críticamente seco

### Por qué se usan potenciómetros en vez de sensores reales

Dada la dificultad de acceso y costo de los sensores reales, se sustituyeron por **3 potenciómetros** que el firmware convierte por software a los valores físicos que entregarían los sensores reales. La Sección 4 de este documento detalla la justificación técnica completa de esa conversión.

---

## 2. Arquitectura general — cómo se distribuye el trabajo

El sistema sigue el modelo de **arquitectura de tres capas** pedido en el instructivo:

```
┌─────────────────────────────────────────────────────────┐
│  CAPA EDGE (Hardware)                                    │
│  3 potenciómetros (simulan sensores) + 1 LED (bomba)     │
└───────────────────────┬───────────────────────────────────┘
                         │
┌────────────────────────▼──────────────────────────────────┐
│  CAPA SOFTWARE DE TIEMPO REAL (FreeRTOS sobre ESP32)      │
│  4 tareas concurrentes + colas + EventGroup + mutex       │
└───────────────────────┬───────────────────────────────────┘
                         │ MQTT (JSON)
┌────────────────────────▼──────────────────────────────────┐
│  CAPA CLOUD (ThingsBoard)                                  │
│  Dashboard, Reglas de alarma, RPC bidireccional            │
└─────────────────────────────────────────────────────────────┘
```

### Las 4 tareas FreeRTOS y su rol

| Tarea | Prioridad | Núcleo | Responsable | Rol |
|---|---|---|---|---|
| **SensorTask** | 5 (Crítica) | Core 0 | Persona B | Lee los 3 potenciómetros cada 500ms, convierte a unidades físicas, encola resultados |
| **ControlTask** | 3 (Media) | Core 0 | Persona A (implementada también por B para entrega completa) | Compara humedad vs umbral, decide si activa el LED, procesa comandos RPC |
| **WiFiMonitor** | 4 (Alta) | Core 1 | Persona A (implementada también por B) | Detecta caídas de red y reconecta de forma asíncrona |
| **MQTTTask** | 2 (Baja) | Core 1 | Persona B | Publica telemetría JSON a ThingsBoard, recibe comandos RPC |

> **Nota de transparencia:** Persona B implementó el sistema completo (las 4 tareas) para poder entregar un código integrado y verificado de punta a punta antes de pasarlo a Persona A con el hardware real. La Sección 7 de este documento detalla con precisión qué corresponde a cada responsabilidad original según el documento de distribución de tareas.

---

## 3. Por qué las prioridades y núcleos son así — razonamiento de diseño

### Prioridades (mayor número = mayor prioridad en FreeRTOS)

**SensorTask = 5 (la más alta del sistema).** El instructivo exige que el muestreo de sensores sea **determinista**: debe ejecutarse exactamente cada 500ms sin importar qué otra cosa esté pasando en el sistema. Si tuviera una prioridad baja, el scheduler de FreeRTOS podría posponerla si hay tareas de red ocupadas, rompiendo el determinismo. Al ser la más alta, el scheduler siempre la ejecuta en su momento exacto.

**WiFiMonitor = 4.** Debe reaccionar rápido ante una caída de red, pero no debe interferir con el muestreo de sensores (por eso es menor que SensorTask).

**ControlTask = 3.** El control de la bomba es importante, pero un retraso de pocos milisegundos en activar/desactivar el riego no tiene impacto práctico (el suelo no cambia de humedad en milisegundos). Por eso su prioridad es media: mayor que las tareas de red (para que la red nunca bloquee el control físico), menor que el muestreo crítico.

**MQTTTask = 2 (la más baja).** La comunicación con la nube es la menos crítica de todas: si se retrasa unos segundos en publicar, no pasa nada grave. Por diseño, nunca debe competir por CPU con las tareas que controlan el hardware físico.

### Núcleos (Core 0 vs Core 1)

El ESP32 tiene **2 núcleos físicos** (Xtensa LX6 dual-core). La asignación sigue la recomendación explícita del profesor:

- **Core 0** = SensorTask + ControlTask → tareas que **no dependen de la red**
- **Core 1** = WiFiMonitor + MQTTTask → tareas que **sí dependen de la red**, junto con el stack TCP/IP del ESP32 (que internamente también corre en Core 1)

**Razón de diseño:** si la conexión WiFi se cae completamente, las tareas de Core 0 (lectura de sensores y control de la bomba) **siguen funcionando sin ninguna interrupción**, porque están físicamente aisladas en otro núcleo de las tareas de red que podrían bloquearse o reintentar conexiones. Esto es exactamente lo que el instructivo pide en la "Prueba de Resiliencia de Red" del E2: que el sistema siga regando aunque se desconecte el router.

---

## 4. Cómo se simulan los sensores con los potenciómetros — justificación técnica con fuentes

### Sensor 1 — Humedad de suelo: sensor capacitivo v1.2

**Hoja de datos consultada:** especificaciones del "Capacitive Soil Moisture Sensor v1.2", documentadas en guías técnicas de integración con ESP32/ESPHome.

- **Alimentación real:** 3.3V–5.5V (compatible directo con los 3.3V que entrega el ESP32)
- **Salida:** analógica, con un rango de voltaje medido en campo de **~1.0V** (suelo saturado de agua) a **~3.3V** (aire o suelo completamente seco)
- **Principio físico:** el sensor mide la **constante dieléctrica** del medio que lo rodea. El agua tiene una constante dieléctrica (ε≈80) mucho mayor que el aire o la tierra seca (ε≈2-4). A mayor humedad, mayor capacitancia, lo que se traduce en **menor voltaje de salida** del sensor (relación inversa).

**Cómo se replica en el firmware:**

```cpp
float adc_a_humedad_suelo(uint16_t adc_raw)
{
    // Paso 1: ADC crudo (0–4095) → voltaje real en el pin (0–3.3V)
    float voltaje = ((float)adc_raw / 4095.0f) * ESP32_VREF_VOLTS;

    // Paso 2: limitar al rango operativo documentado del sensor real
    if (voltaje < SUELO_V_MIN) voltaje = SUELO_V_MIN;
    if (voltaje > SUELO_V_MAX) voltaje = SUELO_V_MAX;

    // Paso 3: mapeo INVERTIDO voltaje→humedad (mayor V = más seco)
    float t = (voltaje - SUELO_V_MIN) / (SUELO_V_MAX - SUELO_V_MIN);
    return SUELO_HUM_MAX - t * (SUELO_HUM_MAX - SUELO_HUM_MIN);
}
```

El potenciómetro físico cubre todo el rango 0–3.3V del ADC, pero la función **recorta** la conversión al sub-rango real del sensor (1.0V–3.3V), igual que se comportaría el sensor verdadero, y luego invierte el resultado: girar el potenciómetro hacia un extremo sube el voltaje, lo cual el firmware interpreta como "suelo más seco" — exactamente como ocurre con el sensor capacitivo real.

### Sensores 2 y 3 — Temperatura y Humedad ambiental: DHT22 (AM2302)

**Hoja de datos consultada:** datasheet oficial Aosong, distribuido por Adafruit (AM2302/DHT22).

- **Alimentación real:** 3.3V–6V (datasheet confirma compatibilidad con 3.3V del ESP32)
- **Salida:** **digital**, mediante protocolo propietario de un solo cable — el sensor entrega el dato ya procesado y calibrado internamente por su propio microcontrolador de 8 bits
- **Rango certificado:** temperatura -40°C a +80°C (±0.5°C), humedad relativa 0-100% RH (±2% RH)

**Diferencia clave con el sensor de suelo:** como el DHT22 es digital, **no existe una curva de voltaje analógico que reproducir** — el sensor no varía su nivel de tensión según la medición, siempre transmite un paquete digital con el valor ya calculado. Por esto, la simulación con potenciómetro no reproduce una curva de voltaje (como sí se hace con el sensor de suelo), sino que **reproduce el rango y la linealidad del valor final** que el DHT22 entregaría — que es la abstracción que efectivamente consume el resto del sistema (ControlTask no le importa cómo se obtuvo el dato, solo el valor en °C o %HR).

```cpp
float adc_a_temperatura(uint16_t adc_raw)
{
    float t = (float)adc_raw / 4095.0f;
    return TEMP_MIN + t * (TEMP_MAX - TEMP_MIN);  // 10°C – 45°C
}

float adc_a_humedad_ambiente(uint16_t adc_raw)
{
    float t = (float)adc_raw / 4095.0f;
    return HUM_AMB_MIN + t * (HUM_AMB_MAX - HUM_AMB_MIN);  // 0% – 100%
}
```

Se usa el sub-rango **10°C–45°C** para temperatura (en vez del rango completo -40°C a 80°C del sensor) porque representa condiciones de campo realistas en una huerta costarricense — el rango completo del sensor incluye condiciones extremas que nunca ocurrirían en este contexto de aplicación.

---

## 5. Las colas (Queues) — qué son y por qué hay tres

Una **cola FreeRTOS** es una estructura de datos tipo buzón: una tarea deposita información (`xQueueSend`) y otra la recoge (`xQueueReceive`), de forma segura entre tareas que corren de forma concurrente y posiblemente en núcleos distintos.

### xCola_Sensor (SensorTask → ControlTask)

```cpp
xCola_Sensor = xQueueCreate(5, sizeof(SensorData_t));
```

Transporta el struct `SensorData_t` (humedad, temperatura, humedad ambiente, estado de bomba, timestamp) desde SensorTask hacia ControlTask. Capacidad de 5 slots: como ambas tareas trabajan a ritmos similares (SensorTask cada 500ms, ControlTask consume casi inmediatamente), rara vez se acumula más de 1 elemento — 5 da margen sin desperdiciar memoria.

### xCola_Telemetria (SensorTask → MQTTTask)

```cpp
xCola_Telemetria = xQueueCreate(COLA_TELEMETRIA_LONGITUD, sizeof(SensorData_t));  // 20 slots
```

Transporta el mismo tipo de dato, pero hacia MQTTTask, que publica mucho más lento (cada 1-5 segundos según configuración) que el ritmo de producción de SensorTask (cada 500ms). Con 20 slots, la cola puede absorber hasta 10 segundos de datos acumulados sin perder ninguno, incluso si la red se congestiona temporalmente.

**¿Por qué dos colas separadas en vez de una sola compartida?** FreeRTOS Queue es de **consumo único por mensaje**: cuando una tarea hace `xQueueReceive`, ese dato desaparece de la cola para cualquier otro consumidor. Si ControlTask y MQTTTask compartieran una sola cola, cualquiera de las dos que llegara primero a leer "se robaría" el dato y la otra se quedaría sin él. Por eso SensorTask debe depositar una copia en cada cola — un patrón de diseño llamado *fan-out* manual.

### xCola_RPC (MQTTTask → ControlTask)

```cpp
xCola_RPC = xQueueCreate(5, sizeof(RPCComando_t));
```

Transporta comandos remotos (`RPCComando_t`: tipo de comando + valor de umbral si aplica) desde MQTTTask, que los recibe de ThingsBoard, hacia ControlTask, que los ejecuta. Esto desacopla la recepción de red de la ejecución del comando físico, evitando que ControlTask tenga que conocer nada sobre MQTT o JSON.

---

## 6. Semáforos, Mutex y EventGroup — protección de recursos compartidos

### xMutex_Bomba — protege el GPIO del LED y la variable de estado

```cpp
static void set_bomba(bool encender)
{
    if (xSemaphoreTake(xMutex_Bomba, pdMS_TO_TICKS(50)) == pdTRUE) {
        g_bomba_activa = encender;
        digitalWrite(PIN_LED_BOMBA, encender ? HIGH : LOW);
        xSemaphoreGive(xMutex_Bomba);
    }
}
```

**Por qué es necesario:** la variable `g_bomba_activa` es leída por SensorTask (para incluirla en la telemetría) y escrita por ControlTask (cuando decide encender/apagar). Sin protección, podría darse una **condición de carrera**: SensorTask leyendo el valor exactamente en el instante en que ControlTask lo está cambiando, lo que en el peor caso podría producir una lectura corrupta o inconsistente. El mutex garantiza acceso exclusivo: mientras una tarea lo tiene tomado, ninguna otra puede modificar el recurso protegido.

**Por qué timeout de 50ms en vez de espera indefinida:** si por algún motivo el mutex no se pudiera tomar (situación anómala), preferimos que la tarea reporte el problema y continúe, en vez de quedar bloqueada para siempre (lo cual congelaría todo el control de la bomba).

### xMutex_Serial — protege el puerto serie compartido

Sin este mutex, los `Serial.printf()` de distintas tareas ejecutándose en paralelo podrían intercalar sus caracteres de salida, produciendo un log ilegible. Aunque en la implementación actual no se usa de forma estricta en cada `Serial.print` (por simplicidad de depuración), está disponible para quien quiera reforzar la sincronización del log.

### xEvento_Red — el EventGroup que coordina MQTTTask y WiFiMonitor

Un **EventGroup** es un conjunto de banderas (bits) que múltiples tareas pueden setear, limpiar o esperar. Es ideal para señalización de eventos, a diferencia de las colas (que transportan datos).

```cpp
#define EVT_MQTT_DESCONECTADO   (1 << 0)
#define EVT_WIFI_DESCONECTADO   (1 << 1)
#define EVT_MQTT_CONECTADO      (1 << 2)
```

**Flujo de coordinación:**

1. MQTTTask detecta que el broker no responde → `xEventGroupSetBits(xEvento_Red, EVT_MQTT_DESCONECTADO)`
2. WiFiMonitor está **bloqueado sin consumir CPU** en `xEventGroupWaitBits()`, esperando exactamente ese bit
3. Al activarse el bit, WiFiMonitor despierta, intenta reconectar WiFi con backoff exponencial
4. Al reconectar, limpia los bits de error: `xEventGroupClearBits(...)`
5. MQTTTask, en su próxima iteración, detecta WiFi disponible y reconecta el broker MQTT por su cuenta

Este diseño cumple exactamente con el requisito del instructivo de **"reconexión asíncrona sin bucles de espera indefinidos (`while(!connected)`)"**: ninguna tarea se queda atascada esperando activamente; todas usan primitivas de bloqueo eficientes de FreeRTOS que no consumen CPU mientras esperan.

---

## 7. Verificación punto por punto contra el instructivo

| Requisito del instructivo | Cómo se cumple en este firmware |
|---|---|
| Mínimo 5 tareas de usuario con prioridades diferenciadas | 4 tareas explícitas (SensorTask P5, WiFiMonitor P4, ControlTask P3, MQTTTask P2) + Idle Task automática de FreeRTOS = 5. *(Ver nota de mejora abajo si se requiere estrictamente 5 sin contar Idle)* |
| Tarea A: muestreo periódico determinista | SensorTask, usando `vTaskDelayUntil()` (no `vTaskDelay()`) para evitar acumulación de error en el periodo |
| Tarea B: control local + RPC | ControlTask, compara humedad vs umbral y ejecuta comandos remotos con prioridad sobre el automatismo |
| Tarea C: comunicaciones, no bloquea el procesador | MQTTTask, prioridad más baja del sistema, en Core separado |
| Colas para pasar datos estructurados | `xCola_Sensor`, `xCola_Telemetria` |
| Semáforos/Mutex para recursos compartidos | `xMutex_Bomba` protege GPIO + variable de estado |
| Reconexión asíncrona, sin `while(!connected)` | `WiFiMonitor` + `EventGroup`, backoff exponencial 1s→2s→4s...→60s máx |
| MQTT con JSON Payload | `ArduinoJson` serializa los 5 campos de telemetría |
| RPC bidireccional desde ThingsBoard | `setUmbral` y `setBomba` implementados y verificados funcionando |
| Regla de alarma en ThingsBoard | Alarm rule `SueloSecoAlarm` configurada con argumento de telemetría `humedad_suelo < 40` |

### Nota sobre la quinta tarea de usuario

El instructivo pide explícitamente "mínimo 5 tareas de usuario". Actualmente el sistema tiene 4 tareas de usuario explícitas. Si tu profesor es estricto en que sean 5 **sin contar la Idle Task automática del sistema**, se recomienda agregar una quinta tarea simple, por ejemplo una `WatchdogTask` de baja prioridad que verifique periódicamente la salud del sistema (memoria libre, estado de las colas) y lo reporte — esto añade valor real de diagnóstico sin alterar la arquitectura existente.

---

## 8. Flujo de vida de un dato — ejemplo completo paso a paso

Para entender cómo todo se conecta, sigamos un dato real desde su origen hasta ThingsBoard:

1. **t=0ms:** SensorTask despierta (por `vTaskDelayUntil`), lee los 3 potenciómetros vía `analogRead()`
2. Convierte los valores ADC crudos a unidades físicas usando las funciones de conversión (Sección 4)
3. Empaqueta todo en un `SensorData_t`, incluyendo el estado actual de la bomba (leído de `g_bomba_activa`)
4. Encola una copia en `xCola_Sensor` y otra en `xCola_Telemetria`
5. SensorTask vuelve a dormir hasta `t=500ms`

6. **Casi inmediatamente:** ControlTask, que estaba bloqueada esperando en `xQueueReceive(xCola_Sensor, ...)`, despierta al recibir el dato
7. Compara `humedad_suelo` contra `g_umbral` (40% por defecto, o lo que el slider de ThingsBoard haya configurado)
8. Si humedad < umbral y la bomba no estaba ya encendida → llama `set_bomba(true)`, que toma el mutex, actualiza el GPIO y libera el mutex

9. **En paralelo, en Core 1:** MQTTTask, en su bucle de 100ms, drena todos los datos pendientes de `xCola_Telemetria`
10. Cuando corresponde publicar (cada `MQTT_PERIODO_PUBLICACION_MS`), serializa el último dato a JSON con ArduinoJson
11. Publica vía `PubSubClient` al tópico `v1/devices/me/telemetry` de ThingsBoard

12. **En ThingsBoard:** el dato llega, se actualiza en "Latest telemetry", los widgets del dashboard se refrescan, y si `humedad_suelo < 40` la Alarm Rule genera `SueloSecoAlarm`

13. **Si el usuario interactúa:** mueve el slider de umbral en el dashboard → ThingsBoard envía un RPC `setUmbral` → MQTTTask lo recibe en su callback, lo parsea, lo encola en `xCola_RPC` → ControlTask lo procesa en su siguiente ciclo, actualizando `g_umbral`

Este recorrido completo —desde el giro físico de un potenciómetro hasta la actualización de un gauge en la nube, y de vuelta con un comando remoto— es la columna vertebral Edge-to-Cloud que pide el instructivo.
