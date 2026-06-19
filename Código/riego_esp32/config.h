// ============================================================
// config.h — Configuración central del Sistema de Riego IoT
// Proyecto III — Taller de Sistemas Embebidos, TEC I-2026
// Persona B: Comunicaciones y Modelado
// ============================================================
// INSTRUCCIONES: Editar SOLO las secciones marcadas con [EDITAR]
// antes de flashear el ESP32.
// ============================================================

#ifndef CONFIG_H
#define CONFIG_H

// ------------------------------------------------------------
// [EDITAR] Credenciales de red WiFi (hotspot del celular)
// ------------------------------------------------------------
#define WIFI_SSID       "Wokwi-GUEST"
#define WIFI_PASSWORD   ""

// ------------------------------------------------------------
// [EDITAR] Credenciales de ThingsBoard
// Obtener el Access Token del dispositivo en ThingsBoard:
// Devices → tu dispositivo → Copy Access Token
// ------------------------------------------------------------
#define TB_HOST         "thingsboard.cloud"     // servidor real administrado por Persona C
#define TB_PORT         1883                     // puerto MQTT estándar
#define TB_TOKEN        "4n3cm8x9mfr2uj41l199"  // token del dispositivo ESP32_Riego (Persona C)

// ------------------------------------------------------------
// Pines de hardware
// IMPORTANTE: GPIO34, GPIO35, GPIO32 son todos del ADC1.
// ADC2 no puede usarse con WiFi activo (limitación del ESP32).
// GPIO34 y GPIO35 son input-only (no necesitan resistencia pull).
// ------------------------------------------------------------
#define PIN_POT_HUMEDAD_SUELO   34   // ADC1_CH6 — simula sensor capacitivo
#define PIN_POT_TEMPERATURA     35   // ADC1_CH7 — simula DHT22 temperatura
#define PIN_POT_HUMEDAD_AMB     32   // ADC1_CH4 — simula DHT22 humedad amb.
#define PIN_LED_BOMBA            2   // LED integrado — simula relé/bomba

// ------------------------------------------------------------
// Rangos físicos de cada sensor simulado
// El potenciómetro produce 0–4095 (ADC 12 bits).
// Estos valores definen a qué rango físico se mapea cada uno.
// Se basan en las hojas de datos de los sensores reales.
// ------------------------------------------------------------

// Sensor capacitivo de humedad de suelo (ej. SoilWatch 10):
//   0%  = suelo completamente seco
//   100% = suelo saturado de agua
// Sensor capacitivo de humedad de suelo v1.2 — datos reales:
//   Fuente: documentación de fabricante y mediciones de campo
//   (proyectos ESPHome/Arduino con este sensor, alimentado a 3.3V)
//   Rango de voltaje de salida real: ~1.0V (saturado de agua)
//   a ~3.3V (aire/seco). Fuera de ese rango el sensor no opera.
#define SUELO_V_MIN      1.0f    // V — voltaje en suelo saturado de agua
#define SUELO_V_MAX      3.3f    // V — voltaje en aire / suelo seco
#define ESP32_VREF_VOLTS 3.3f    // V — voltaje de referencia del ADC del ESP32

#define SUELO_HUM_MIN    0.0f    // % humedad mínima
#define SUELO_HUM_MAX  100.0f   // % humedad máxima

// DHT22 — Temperatura:
//   Rango real del sensor: -40°C a +80°C
//   Para el proyecto simulamos un rango más realista de campo:
#define TEMP_MIN       10.0f    // °C mínimo simulado
#define TEMP_MAX       45.0f    // °C máximo simulado

// DHT22 — Humedad ambiental:
//   Rango real del sensor: 0% HR a 100% HR
#define HUM_AMB_MIN     0.0f   // % HR mínima
#define HUM_AMB_MAX   100.0f  // % HR máxima

// ------------------------------------------------------------
// Parámetros de control del riego
// ------------------------------------------------------------
#define UMBRAL_HUMEDAD_DEFAULT  40.0f  // % — activa bomba si humedad < umbral
#define PERIODO_SENSOR_MS        500   // ms — periodo determinista de SensorTask

// ------------------------------------------------------------
// Parámetros de comunicación MQTT
// ------------------------------------------------------------
#define MQTT_PERIODO_PUBLICACION_MS   1000  // ms entre publicaciones normales
#define MQTT_KEEPALIVE_SEG              60  // segundos de keepalive MQTT
#define MQTT_TIMEOUT_RECONEXION_MS   60000  // 60 s máximo para reconectar

// Tópicos MQTT de ThingsBoard (no modificar — son fijos del protocolo TB)
#define TB_TOPICO_TELEMETRIA   "v1/devices/me/telemetry"
#define TB_TOPICO_RPC_REQ      "v1/devices/me/rpc/request/+"  // suscripción
#define TB_TOPICO_RPC_RESP     "v1/devices/me/rpc/response/"  // publicación

// ------------------------------------------------------------
// Parámetros de las tareas FreeRTOS
// Prioridades: mayor número = mayor prioridad
// Stack en palabras de 32 bits (1 palabra = 4 bytes)
// ------------------------------------------------------------
#define TASK_PRIO_SENSOR      5   // Crítica — SensorTask
#define TASK_PRIO_MQTT        2   // Baja     — MQTTTask
#define TASK_STACK_SENSOR  3072   // palabras × 4 = 12 KB (margen para printf con floats)
#define TASK_STACK_MQTT    4096   // palabras × 4 = 16 KB (MQTT necesita más)

// Asignación de núcleos (recomendación del profesor)
#define CORE_SENSOR_Y_CONTROL  0  // Core 0: tareas locales (sensor, control)
#define CORE_WIFI_Y_MQTT       1  // Core 1: WiFi + MQTT (stack TCP/IP del ESP32)

// ------------------------------------------------------------
// EventGroup — bits de evento para coordinación entre tareas
// Cada bit representa un evento distinto (máx 24 bits útiles)
// ------------------------------------------------------------
#define EVT_MQTT_DESCONECTADO   (1 << 0)  // bit 0: broker MQTT no responde
#define EVT_WIFI_DESCONECTADO   (1 << 1)  // bit 1: WiFi caído
#define EVT_MQTT_CONECTADO      (1 << 2)  // bit 2: MQTT reconectado OK

// ------------------------------------------------------------
// Cola xTelemetry — dimensionamiento
// Capacidad: cuántos paquetes puede almacenar sin que se pierdan.
// Con periodo de sensor 500ms y publicación cada 5s → 10 muestras máx.
// Ponemos 20 para tener margen ante variaciones de latencia de red.
// ------------------------------------------------------------
#define COLA_TELEMETRIA_LONGITUD   20   // cantidad de structs SensorData_t

#endif // CONFIG_H
