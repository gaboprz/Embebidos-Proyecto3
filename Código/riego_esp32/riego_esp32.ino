// ============================================================
// riego_esp32.ino — Sistema de Riego IoT — VERSIÓN WOKWI
// Proyecto III — Taller de Sistemas Embebidos, TEC I-2026
// ============================================================
// TODO EL CÓDIGO EN UN SOLO ARCHIVO .ino
// (Wokwi free tier tiene problemas guardando muchos archivos
//  .h/.cpp separados, así que consolidamos todo aquí. Solo
//  config.h queda separado porque es lo único que se edita.)
//
// ESTRUCTURA INTERNA DE ESTE ARCHIVO (usá Ctrl+F para saltar):
//   SECCIÓN 1: Includes y tipos compartidos (tipos.h fusionado)
//   SECCIÓN 2: Recursos FreeRTOS globales (colas, eventgroup, mutex)
//   SECCIÓN 3: SensorTask   (lee potenciómetros, encola datos)
//   SECCIÓN 4: ControlTask  (decide si activa el LED/bomba)
//   SECCIÓN 5: MQTTTask     (publica a ThingsBoard, recibe RPC)
//   SECCIÓN 6: WiFiMonitor  (reconexión asíncrona)
//   SECCIÓN 7: setup() y loop()
//
// LIBRERÍAS (agregar en Wokwi con el ícono de librería):
//   - PubSubClient   by Nick O'Leary
//   - ArduinoJson    by Benoit Blanchon
// ============================================================

#include "Arduino.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

#include "config.h"

// ============================================================
// SECCIÓN 1 — Tipos de datos compartidos (antes en tipos.h)
// ============================================================

// Paquete de telemetría que viaja por las colas.
// SensorTask lo produce; ControlTask y MQTTTask lo consumen.
typedef struct {
    float    humedad_suelo;    // % (0.0–100.0)
    float    temperatura;      // °C (10.0–45.0)
    float    humedad_ambiente; // % HR (0.0–100.0)
    bool     bomba_activa;     // estado actual del LED/bomba
    uint32_t timestamp_ms;     // momento de la lectura
} SensorData_t;

// Comando RPC recibido desde ThingsBoard
typedef enum {
    RPC_NINGUNO = 0,
    RPC_SET_UMBRAL,
    RPC_BOMBA_MANUAL_ON,
    RPC_BOMBA_MANUAL_OFF
} TipoRPC_t;

typedef struct {
    TipoRPC_t tipo;
    float     nuevo_umbral;
} RPCComando_t;

// ============================================================
// SECCIÓN 2 — Recursos FreeRTOS globales
// ============================================================

QueueHandle_t      xCola_Sensor      = NULL;  // SensorTask → ControlTask
QueueHandle_t      xCola_Telemetria  = NULL;  // SensorTask → MQTTTask
QueueHandle_t      xCola_RPC         = NULL;  // MQTTTask   → ControlTask
EventGroupHandle_t xEvento_Red       = NULL;  // MQTTTask  ↔ WiFiMonitor
SemaphoreHandle_t  xMutex_Bomba      = NULL;  // protege GPIO LED
SemaphoreHandle_t  xMutex_Serial     = NULL;  // protege Serial.print

static TaskHandle_t h_sensor_task  = NULL;
static TaskHandle_t h_control_task = NULL;
static TaskHandle_t h_mqtt_task    = NULL;
static TaskHandle_t h_wifi_task    = NULL;

// Estado global de la bomba — protegido por xMutex_Bomba
static volatile bool  g_bomba_activa = false;
static volatile float g_umbral       = UMBRAL_HUMEDAD_DEFAULT;
static volatile bool  g_modo_manual  = false;
// Momento (en ms de FreeRTOS tick) en que se activó el modo manual.
// Se usa para que el modo manual EXPIRE solo tras unos segundos,
// evitando que un switch quede "atascado" bloqueando el control
// automático para siempre si el usuario olvida soltarlo.
static volatile uint32_t g_modo_manual_inicio_ms = 0;
#define DURACION_MODO_MANUAL_MS  10000  // 10 segundos de override manual

// Estado de conexión MQTT — leído por sensor_task para diagnóstico
static volatile bool s_mqtt_conectado = false;

// Cliente WiFi/MQTT (usado en SECCIÓN 5)
static WiFiClient   s_wifi_client;
static PubSubClient s_mqtt_client(s_wifi_client);

// Forward declarations de las funciones de tarea (definidas abajo)
void sensor_task(void* pvParameters);
void control_task(void* pvParameters);
void mqtt_task(void* pvParameters);
void wifi_monitor_task(void* pvParameters);


// ============================================================
// SECCIÓN 3 — SensorTask (Prioridad 5, Core 0)
// ============================================================
// ¿QUÉ HACE?
//   Lee los 3 potenciómetros vía ADC1 cada 500 ms de forma
//   determinista (vTaskDelayUntil), convierte cada lectura a
//   la unidad física que simula, y encola el resultado en
//   DOS colas: una para ControlTask y otra para MQTTTask.
//
// SIMULACIÓN DE SENSORES — fundamento de cada curva, con datos
// verificados de hojas de especificaciones reales:
//
//   SENSOR 1 — Humedad de suelo: sensor capacitivo v1.2
//     (familia genérica vendida como "Capacitive Soil Moisture
//     Sensor v1.2", usada en innumerables proyectos ESP32/Arduino)
//     - Alimentación: 3.3–5.5V (compatible directo con 3.3V del ESP32)
//     - Salida: ANALÓGICA, rango medido típico de ~1.0V (suelo
//       saturado/agua) a ~3.3V (aire/suelo seco) cuando se alimenta
//       a 3.3V — fuente: mediciones de campo documentadas en guías
//       ESPHome/Arduino para este sensor.
//     - Principio físico: mide la constante dieléctrica del medio.
//       Agua (ε≈80) >> aire o tierra seca (ε≈2–4). A mayor humedad,
//       mayor capacitancia → menor reactancia al pulso de medición
//       → MENOR voltaje de salida. Por eso la curva es INVERTIDA:
//         agua/húmedo  → V≈1.0V → ADC bajo  → humedad reportada 100%
//         aire/seco    → V≈3.3V → ADC alto  → humedad reportada 0%
//     - El potenciómetro cubre 0–3.3V (todo su recorrido), pero la
//       conversión solo trata como "señal de sensor" el sub-rango
//       1.0–3.3V, igual que el sensor real — ver SUELO_V_MIN/MAX.
//
//   SENSORES 2 y 3 — Temperatura y Humedad ambiental: DHT22 (AM2302)
//     - Alimentación: 3.3–6V (datasheet Aosong / Adafruit AM2302)
//     - Salida: DIGITAL de un solo cable (protocolo propietario,
//       NO es una señal analógica de voltaje proporcional). El DHT22
//       entrega directamente el valor ya calibrado por su propio
//       microcontrolador interno de 8 bits.
//     - Por ser digital, no existe una "curva de voltaje" que
//       replicar con un potenciómetro. Lo que simulamos es el VALOR
//       FINAL que el sensor entregaría, dentro de su rango certificado:
//         Temperatura: -40°C a +80°C,±0.5°C (usamos sub-rango de
//           campo realista 10–45°C para una huerta en Costa Rica)
//         Humedad ambiental: 0–100% RH, ±2% RH (rango completo)
//     - Mapeo DIRECTO (no invertido): pot al mínimo = valor mínimo,
//       pot al máximo = valor máximo. Esto es una simplificación
//       consciente: como el DHT22 no varía su voltaje de salida con
//       la medición (es digital), no hay una curva física de voltaje
//       que reproducir; replicamos el rango y la linealidad del dato
//       ya procesado, que es la abstracción que el resto del sistema
//       (ControlTask, MQTTTask, ThingsBoard) realmente consume.
// ============================================================

static void sensor_adc_init()
{
    // Usamos analogRead() estándar de Arduino en vez de las funciones
    // de bajo nivel esp_adc_cal/driver/adc.h. Esas funciones leen
    // valores de calibración de fábrica (eFuse) que en un chip
    // SIMULADO pueden no existir correctamente, causando un crash
    // silencioso muy temprano (antes de que se vea cualquier log).
    // analogRead() ya configura internamente el ADC con valores
    // seguros por defecto — es la opción robusta para simulación.
    analogReadResolution(12);  // 0–4095, igual que el hardware real
    Serial.println("[SensorTask] ADC configurado (analogRead). Pines: GPIO34/35/32");
}

static uint16_t leer_adc_promediado(uint8_t pin, uint8_t n)
{
    uint32_t suma = 0;
    for (uint8_t i = 0; i < n; i++) suma += analogRead(pin);
    return (uint16_t)(suma / n);
}

// Curva invertida basada en voltaje real del sensor capacitivo v1.2.
// Convertimos primero el ADC crudo a voltaje (0–3.3V), luego
// recortamos al sub-rango operativo real del sensor (1.0V–3.3V),
// y por último invertimos a porcentaje de humedad.
float adc_a_humedad_suelo(uint16_t adc_raw)
{
    // Paso 1: ADC crudo (0–4095) → voltaje real en el pin (0–3.3V)
    float voltaje = ((float)adc_raw / 4095.0f) * ESP32_VREF_VOLTS;

    // Paso 2: limitar al rango operativo documentado del sensor real
    // (fuera de 1.0–3.3V, el sensor real no opera de forma confiable)
    if (voltaje < SUELO_V_MIN) voltaje = SUELO_V_MIN;
    if (voltaje > SUELO_V_MAX) voltaje = SUELO_V_MAX;

    // Paso 3: mapeo INVERTIDO voltaje→humedad (mayor V = más seco)
    float t = (voltaje - SUELO_V_MIN) / (SUELO_V_MAX - SUELO_V_MIN);
    return SUELO_HUM_MAX - t * (SUELO_HUM_MAX - SUELO_HUM_MIN);
}

// Curva directa: simula el valor ya procesado que entregaría el
// DHT22 (sensor digital, sin curva de voltaje real que reproducir)
float adc_a_temperatura(uint16_t adc_raw)
{
    float t = (float)adc_raw / 4095.0f;
    return TEMP_MIN + t * (TEMP_MAX - TEMP_MIN);
}

// Curva directa: simula el valor ya procesado que entregaría el
// DHT22 (sensor digital, sin curva de voltaje real que reproducir)
float adc_a_humedad_ambiente(uint16_t adc_raw)
{
    float t = (float)adc_raw / 4095.0f;
    return HUM_AMB_MIN + t * (HUM_AMB_MAX - HUM_AMB_MIN);
}

void sensor_task(void* pvParameters)
{
    Serial.println("[SensorTask] Iniciada en Core 0, prioridad 5");
    sensor_adc_init();

    const TickType_t periodo = pdMS_TO_TICKS(PERIODO_SENSOR_MS);
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1)
    {
        uint16_t raw_suelo   = leer_adc_promediado(PIN_POT_HUMEDAD_SUELO, 8); // GPIO34
        uint16_t raw_temp    = leer_adc_promediado(PIN_POT_TEMPERATURA, 8);  // GPIO35
        uint16_t raw_hum_amb = leer_adc_promediado(PIN_POT_HUMEDAD_AMB, 8);  // GPIO32

        SensorData_t datos;
        datos.humedad_suelo    = adc_a_humedad_suelo(raw_suelo);
        datos.temperatura      = adc_a_temperatura(raw_temp);
        datos.humedad_ambiente = adc_a_humedad_ambiente(raw_hum_amb);
        datos.bomba_activa     = g_bomba_activa;  // lectura directa (volatile bool es atómica)
        datos.timestamp_ms     = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);

        if (xQueueSend(xCola_Sensor, &datos, 0) != pdTRUE) {
            Serial.println("[SensorTask] WARN: xCola_Sensor llena");
        }
        if (xQueueSend(xCola_Telemetria, &datos, 0) != pdTRUE) {
            Serial.println("[SensorTask] WARN: xCola_Telemetria llena");
        }

        Serial.printf("[SensorTask] Suelo:%.1f%% Temp:%.1f°C HumAmb:%.1f%% Bomba:%s\n",
                      datos.humedad_suelo, datos.temperatura,
                      datos.humedad_ambiente,
                      datos.bomba_activa ? "ON" : "OFF");

        vTaskDelayUntil(&xLastWakeTime, periodo);
    }
    vTaskDelete(NULL);
}


// ============================================================
// SECCIÓN 4 — ControlTask (Prioridad 3, Core 0)
// ============================================================
// ¿QUÉ HACE?
//   Lee xCola_Sensor (bloqueante, con timeout). Compara humedad
//   de suelo con el umbral. Si humedad < umbral, enciende el LED
//   (simula bomba). Procesa comandos RPC con prioridad sobre el
//   control automático (modo manual).
// ============================================================

static void set_bomba(bool encender)
{
    if (xSemaphoreTake(xMutex_Bomba, pdMS_TO_TICKS(50)) == pdTRUE) {
        g_bomba_activa = encender;
        digitalWrite(PIN_LED_BOMBA, encender ? HIGH : LOW);
        xSemaphoreGive(xMutex_Bomba);
        Serial.printf("[ControlTask] Bomba %s\n", encender ? "ENCENDIDA" : "APAGADA");
    } else {
        Serial.println("[ControlTask] ERROR: timeout esperando xMutex_Bomba");
    }
}

static int procesar_rpc()
{
    RPCComando_t cmd;
    int procesados = 0;

    while (xQueueReceive(xCola_RPC, &cmd, 0) == pdTRUE) {
        switch (cmd.tipo) {
            case RPC_SET_UMBRAL:
                g_umbral = cmd.nuevo_umbral;
                // El umbral SIEMPRE se puede cambiar, sin afectar el
                // modo manual (son conceptos independientes).
                g_umbral = cmd.nuevo_umbral;
                Serial.printf("[ControlTask] RPC: nuevo umbral = %.1f%%\n", cmd.nuevo_umbral);
                break;
            case RPC_BOMBA_MANUAL_ON:
                // Activa un override manual TEMPORAL: fuerza la bomba
                // encendida durante DURACION_MODO_MANUAL_MS. Pasado ese
                // tiempo, el control vuelve solo al modo automático —
                // así nunca queda "atascado" en manual indefinidamente.
                g_modo_manual = true;
                g_modo_manual_inicio_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
                set_bomba(true);
                Serial.println("[ControlTask] RPC: bomba forzada ON (manual, 10s)");
                break;
            case RPC_BOMBA_MANUAL_OFF:
                // Mismo concepto que ON, pero forzando apagado.
                g_modo_manual = true;
                g_modo_manual_inicio_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
                set_bomba(false);
                Serial.println("[ControlTask] RPC: bomba forzada OFF (manual, 10s)");
                break;
            default:
                break;
        }
        procesados++;
    }
    return procesados;
}

void control_task(void* pvParameters)
{
    Serial.println("[ControlTask] Iniciada en Core 0, prioridad 3");
    pinMode(PIN_LED_BOMBA, OUTPUT);
    digitalWrite(PIN_LED_BOMBA, LOW);

    SensorData_t datos;

    while (1)
    {
        procesar_rpc();

        // Verificar si el modo manual ya expiró (pasaron 10 segundos
        // desde que se activó por última vez). Si expiró, volvemos
        // automáticamente al control por humedad — así el switch
        // nunca puede dejar el sistema "atascado" en manual.
        if (g_modo_manual) {
            uint32_t ahora_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
            if ((ahora_ms - g_modo_manual_inicio_ms) >= DURACION_MODO_MANUAL_MS) {
                g_modo_manual = false;
                Serial.println("[ControlTask] Modo manual expirado — control automático reanudado");
            }
        }

        BaseType_t hay_dato = xQueueReceive(xCola_Sensor, &datos, pdMS_TO_TICKS(600));
        if (hay_dato != pdTRUE) {
            Serial.println("[ControlTask] WARN: timeout esperando dato de sensor");
            continue;
        }

        if (!g_modo_manual) {
            float umbral_actual = g_umbral;
            if (datos.humedad_suelo < umbral_actual) {
                if (!g_bomba_activa) {
                    set_bomba(true);
                    Serial.printf("[ControlTask] Riego ON — Suelo:%.1f%% < Umbral:%.1f%%\n",
                                  datos.humedad_suelo, umbral_actual);
                }
            } else {
                if (g_bomba_activa) {
                    set_bomba(false);
                    Serial.printf("[ControlTask] Riego OFF — Suelo:%.1f%% >= Umbral:%.1f%%\n",
                                  datos.humedad_suelo, umbral_actual);
                }
            }
        }
    }
    vTaskDelete(NULL);
}


// ============================================================
// SECCIÓN 5 — MQTTTask (Prioridad 2, Core 1)
// ============================================================
// ¿QUÉ HACE?
//   Publica telemetría JSON a ThingsBoard cada 5s. Recibe RPC
//   (setUmbral, setBomba) y los encola para ControlTask. Si el
//   broker no responde, activa EVT_MQTT_DESCONECTADO para que
//   WiFiMonitor reconecte.
// ============================================================

static uint32_t s_ultima_publicacion_ms = 0;
static SensorData_t s_ultimo_dato = {0};
static bool s_hay_dato_valido = false;

static void callback_mqtt_mensaje(char* topico, byte* payload, unsigned int longitud)
{
    char buffer[256];
    if (longitud >= sizeof(buffer)) longitud = sizeof(buffer) - 1;
    memcpy(buffer, payload, longitud);
    buffer[longitud] = '\0';

    Serial.printf("[MQTTTask] RPC recibido: %s | Payload: %s\n", topico, buffer);

    StaticJsonDocument<256> doc;
    if (deserializeJson(doc, buffer) != DeserializationError::Ok) {
        Serial.println("[MQTTTask] ERROR parseando JSON RPC");
        return;
    }

    const char* metodo = doc["method"];
    if (!metodo) return;

    // ----------------------------------------------------------
    // Métodos "get": ThingsBoard los llama automáticamente cuando
    // un widget (Slider, Round Switch) carga o se actualiza, para
    // mostrar el valor ACTUAL del dispositivo antes de que el
    // usuario interactúe. Si no respondemos, el widget muestra
    // "Request timeout" y no puede inicializarse correctamente.
    // Estos métodos se responden de inmediato (no pasan por la
    // cola RPC, porque solo son lectura, no piden ninguna acción).
    // ----------------------------------------------------------
    if (strcmp(metodo, "getUmbral") == 0) {
        char resp[64];
        snprintf(resp, sizeof(resp), "%.1f", g_umbral);
        char* request_id = strrchr(topico, '/');
        if (request_id) {
            char topico_resp[128];
            snprintf(topico_resp, sizeof(topico_resp), "%s%s", TB_TOPICO_RPC_RESP, request_id + 1);
            s_mqtt_client.publish(topico_resp, resp);
            Serial.printf("[MQTTTask] Respondido getUmbral = %s\n", resp);
        }
        return;
    }
    if (strcmp(metodo, "getBomba") == 0) {
        const char* resp = g_bomba_activa ? "true" : "false";
        char* request_id = strrchr(topico, '/');
        if (request_id) {
            char topico_resp[128];
            snprintf(topico_resp, sizeof(topico_resp), "%s%s", TB_TOPICO_RPC_RESP, request_id + 1);
            s_mqtt_client.publish(topico_resp, resp);
            Serial.printf("[MQTTTask] Respondido getBomba = %s\n", resp);
        }
        return;
    }

    RPCComando_t cmd = {RPC_NINGUNO, 0.0f};

    if (strcmp(metodo, "setUmbral") == 0) {
        cmd.tipo = RPC_SET_UMBRAL;
        cmd.nuevo_umbral = doc["params"]["value"] | UMBRAL_HUMEDAD_DEFAULT;
    } else if (strcmp(metodo, "setBomba") == 0) {
        bool valor = doc["params"]["value"] | false;
        cmd.tipo = valor ? RPC_BOMBA_MANUAL_ON : RPC_BOMBA_MANUAL_OFF;
    } else {
        Serial.printf("[MQTTTask] WARN: método desconocido: %s\n", metodo);
        return;
    }

    if (xQueueSend(xCola_RPC, &cmd, 0) != pdTRUE) {
        Serial.println("[MQTTTask] WARN: xCola_RPC llena");
    }

    // Responder el RPC (ThingsBoard espera ACK)
    char* request_id = strrchr(topico, '/');
    if (request_id) {
        char topico_resp[128];
        snprintf(topico_resp, sizeof(topico_resp), "%s%s", TB_TOPICO_RPC_RESP, request_id + 1);
        s_mqtt_client.publish(topico_resp, "{\"result\":\"ok\"}");
    }
}

static bool intentar_conexion_mqtt()
{
    if (!WiFi.isConnected()) return false;

    Serial.printf("[MQTTTask] Conectando a %s:%d...\n", TB_HOST, TB_PORT);
    String client_id = "ESP32_Riego_" + String((uint32_t)ESP.getEfuseMac(), HEX);

    bool exito = s_mqtt_client.connect(client_id.c_str(), TB_TOKEN, NULL);

    if (exito) {
        Serial.println("[MQTTTask] Conectado a ThingsBoard");
        s_mqtt_client.subscribe(TB_TOPICO_RPC_REQ);
        s_mqtt_conectado = true;
        xEventGroupSetBits(xEvento_Red, EVT_MQTT_CONECTADO);
        xEventGroupClearBits(xEvento_Red, EVT_MQTT_DESCONECTADO);
    } else {
        Serial.printf("[MQTTTask] Fallo conexión MQTT. Estado: %d\n", s_mqtt_client.state());
    }
    return exito;
}

static void publicar_telemetria(const SensorData_t* datos)
{
    StaticJsonDocument<256> doc;
    doc["humedad_suelo"]    = round(datos->humedad_suelo * 10.0f) / 10.0f;
    doc["temperatura"]      = round(datos->temperatura * 10.0f) / 10.0f;
    doc["humedad_ambiente"] = round(datos->humedad_ambiente * 10.0f) / 10.0f;
    doc["bomba_activa"]     = datos->bomba_activa;
    // Campo adicional en texto plano: algunos widgets de ThingsBoard
    // (como el Value Card básico) no interpretan booleanos true/false
    // correctamente y muestran "N/A". Este campo de texto es una
    // alternativa robusta que cualquier widget puede mostrar sin
    // necesitar configuración especial de tipo de dato.
    doc["bomba_estado"]     = datos->bomba_activa ? "ENCENDIDA" : "APAGADA";

    char payload[256];
    size_t longitud = serializeJson(doc, payload, sizeof(payload));

    if (s_mqtt_client.publish(TB_TOPICO_TELEMETRIA, payload, longitud)) {
        Serial.printf("[MQTTTask] Publicado: %s\n", payload);
    } else {
        Serial.println("[MQTTTask] Fallo publicación MQTT");
        s_mqtt_conectado = false;
        xEventGroupSetBits(xEvento_Red, EVT_MQTT_DESCONECTADO);
    }
}

void mqtt_task(void* pvParameters)
{
    Serial.println("[MQTTTask] Iniciada en Core 1, prioridad 2");

    s_mqtt_client.setServer(TB_HOST, TB_PORT);
    s_mqtt_client.setCallback(callback_mqtt_mensaje);
    s_mqtt_client.setBufferSize(512);
    s_mqtt_client.setKeepAlive(MQTT_KEEPALIVE_SEG);

    Serial.println("[MQTTTask] Esperando WiFi...");
    while (!WiFi.isConnected()) {
        vTaskDelay(pdMS_TO_TICKS(500));
    }
    Serial.println("[MQTTTask] WiFi disponible. Conectando MQTT...");
    intentar_conexion_mqtt();

    while (1)
    {
        if (!s_mqtt_client.connected()) {
            s_mqtt_conectado = false;
            xEventGroupSetBits(xEvento_Red, EVT_MQTT_DESCONECTADO);

            if (WiFi.isConnected()) {
                Serial.println("[MQTTTask] MQTT desconectado, reintentando...");
                intentar_conexion_mqtt();
            }
            if (!s_mqtt_client.connected()) {
                vTaskDelay(pdMS_TO_TICKS(5000));
                continue;
            }
        }

        s_mqtt_client.loop();

        SensorData_t datos_nuevos;
        while (xQueueReceive(xCola_Telemetria, &datos_nuevos, 0) == pdTRUE) {
            s_ultimo_dato = datos_nuevos;
            s_hay_dato_valido = true;
        }

        uint32_t ahora_ms = (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
        bool es_momento = (ahora_ms - s_ultima_publicacion_ms) >= MQTT_PERIODO_PUBLICACION_MS;

        if (s_hay_dato_valido && es_momento && s_mqtt_client.connected()) {
            publicar_telemetria(&s_ultimo_dato);
            s_ultima_publicacion_ms = ahora_ms;
        }

        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDelete(NULL);
}

bool mqtt_esta_conectado() { return s_mqtt_conectado; }


// ============================================================
// SECCIÓN 6 — WiFiMonitor (Prioridad 4, Core 1)
// ============================================================
// ¿QUÉ HACE?
//   Espera (sin consumir CPU) hasta que MQTTTask señalice un
//   problema de red. Reconecta WiFi con backoff exponencial
//   (1s, 2s, 4s... hasta 60s máx) sin bloquear las tareas
//   locales (SensorTask y ControlTask siguen en Core 0).
// ============================================================

void wifi_monitor_task(void* pvParameters)
{
    Serial.println("[WiFiMonitor] Iniciada en Core 1, prioridad 4");
    uint32_t delay_reintento_ms = 1000;

    while (1)
    {
        EventBits_t bits = xEventGroupWaitBits(
            xEvento_Red,
            EVT_MQTT_DESCONECTADO | EVT_WIFI_DESCONECTADO,
            pdFALSE, pdFALSE, portMAX_DELAY
        );

        Serial.printf("[WiFiMonitor] Problema de red detectado (bits: 0x%02X)\n",
                      (unsigned int)bits);

        if (!WiFi.isConnected()) {
            Serial.println("[WiFiMonitor] WiFi desconectado. Reconectando...");
            delay_reintento_ms = 1000;

            while (!WiFi.isConnected()) {
                WiFi.reconnect();
                Serial.printf("[WiFiMonitor] Esperando %lu ms...\n",
                              (unsigned long)delay_reintento_ms);
                vTaskDelay(pdMS_TO_TICKS(delay_reintento_ms));
                delay_reintento_ms *= 2;
                if (delay_reintento_ms > MQTT_TIMEOUT_RECONEXION_MS) {
                    delay_reintento_ms = MQTT_TIMEOUT_RECONEXION_MS;
                }
            }
            Serial.printf("[WiFiMonitor] WiFi reconectado. IP: %s\n",
                          WiFi.localIP().toString().c_str());
        }

        xEventGroupClearBits(xEvento_Red, EVT_WIFI_DESCONECTADO | EVT_MQTT_DESCONECTADO);
        Serial.println("[WiFiMonitor] Red disponible. Esperando próximo evento...");
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
    vTaskDelete(NULL);
}


// ============================================================
// SECCIÓN 7 — setup() y loop()
// ============================================================

void setup()
{
    Serial.begin(115200);
    delay(1000);

    Serial.println("\n========================================");
    Serial.println("  Sistema de Riego Automatico IoT");
    Serial.println("  Taller Sistemas Embebidos — TEC 2026");
    Serial.println("========================================\n");

    pinMode(PIN_LED_BOMBA, OUTPUT);
    digitalWrite(PIN_LED_BOMBA, LOW);
    Serial.printf("[Setup] Pin LED bomba: GPIO%d\n", PIN_LED_BOMBA);

    Serial.printf("[Setup] Conectando a WiFi: %s\n", WIFI_SSID);
    WiFi.mode(WIFI_STA);
    // NOTA WOKWI: Wokwi-GUEST requiere especificar el canal (6) para
    // una conexión confiable en el simulador. En hardware real, el
    // canal se autodetecta y este parámetro no es necesario, pero
    // no hace daño dejarlo (ESP32 lo ignora si no aplica).
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD, 6);
    uint8_t intentos = 0;
    while (!WiFi.isConnected() && intentos < 20) {
        delay(500);
        Serial.print(".");
        intentos++;
    }
    Serial.println();
    if (WiFi.isConnected()) {
        Serial.printf("[Setup] WiFi conectado. IP: %s\n", WiFi.localIP().toString().c_str());
    } else {
        Serial.println("[Setup] WiFi no disponible al inicio — WiFiMonitor reintentara");
    }

    xCola_Sensor = xQueueCreate(5, sizeof(SensorData_t));
    configASSERT(xCola_Sensor != NULL);
    Serial.println("[Setup] xCola_Sensor creada (5 slots)");

    xCola_Telemetria = xQueueCreate(COLA_TELEMETRIA_LONGITUD, sizeof(SensorData_t));
    configASSERT(xCola_Telemetria != NULL);
    Serial.printf("[Setup] xCola_Telemetria creada (%d slots)\n", COLA_TELEMETRIA_LONGITUD);

    xCola_RPC = xQueueCreate(5, sizeof(RPCComando_t));
    configASSERT(xCola_RPC != NULL);
    Serial.println("[Setup] xCola_RPC creada (5 slots)");

    xEvento_Red = xEventGroupCreate();
    configASSERT(xEvento_Red != NULL);
    Serial.println("[Setup] xEvento_Red creado");

    xMutex_Bomba = xSemaphoreCreateMutex();
    configASSERT(xMutex_Bomba != NULL);
    Serial.println("[Setup] xMutex_Bomba creado");

    xMutex_Serial = xSemaphoreCreateMutex();
    configASSERT(xMutex_Serial != NULL);
    Serial.println("[Setup] xMutex_Serial creado");

    BaseType_t ret;

    ret = xTaskCreatePinnedToCore(sensor_task, "SensorTask",
                                   TASK_STACK_SENSOR, NULL,
                                   TASK_PRIO_SENSOR, &h_sensor_task,
                                   CORE_SENSOR_Y_CONTROL);
    configASSERT(ret == pdPASS);
    Serial.println("[Setup] SensorTask  creada (Core 0, Prior 5)");

    ret = xTaskCreatePinnedToCore(control_task, "ControlTask",
                                   3072, NULL, 3, &h_control_task,
                                   CORE_SENSOR_Y_CONTROL);
    configASSERT(ret == pdPASS);
    Serial.println("[Setup] ControlTask creada (Core 0, Prior 3)");

    ret = xTaskCreatePinnedToCore(wifi_monitor_task, "WiFiMonitor",
                                   2048, NULL, 4, &h_wifi_task,
                                   CORE_WIFI_Y_MQTT);
    configASSERT(ret == pdPASS);
    Serial.println("[Setup] WiFiMonitor creada (Core 1, Prior 4)");

    ret = xTaskCreatePinnedToCore(mqtt_task, "MQTTTask",
                                   TASK_STACK_MQTT, NULL,
                                   TASK_PRIO_MQTT, &h_mqtt_task,
                                   CORE_WIFI_Y_MQTT);
    configASSERT(ret == pdPASS);
    Serial.println("[Setup] MQTTTask    creada (Core 1, Prior 2)");

    Serial.println("\n[Setup] Sistema completo iniciado.\n");
}

void loop()
{
    vTaskDelay(pdMS_TO_TICKS(30000));

    Serial.println("\n--- MONITOR DEL SISTEMA ---");
    Serial.printf("  Heap libre:     %lu bytes\n", (unsigned long)esp_get_free_heap_size());
    Serial.printf("  Cola sensor:    %d/5 slots\n", uxQueueMessagesWaiting(xCola_Sensor));
    Serial.printf("  Cola telemetria:%d/%d slots\n",
                  uxQueueMessagesWaiting(xCola_Telemetria), COLA_TELEMETRIA_LONGITUD);
    Serial.printf("  WiFi:  %s\n", WiFi.isConnected() ? "CONECTADO" : "DESCONECTADO");
    Serial.printf("  MQTT:  %s\n", mqtt_esta_conectado() ? "CONECTADO" : "DESCONECTADO");
    Serial.printf("  Bomba: %s | Umbral: %.1f%%\n",
                  g_bomba_activa ? "ON" : "OFF", g_umbral);
    Serial.println("---------------------------\n");
}
