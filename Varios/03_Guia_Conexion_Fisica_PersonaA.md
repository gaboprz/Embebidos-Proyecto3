# Guía de Conexión Física — ESP32 Real con Hardware Físico

**Proyecto III — Taller de Sistemas Embebidos, I Semestre 2026**
**Destinatario:** Persona A (Hardware y Firmware de Control Local)
**Autor:** Persona B (Comunicaciones y Modelado del Sistema)

Este documento explica exactamente cómo conectar los 3 potenciómetros y el LED al ESP32 físico, para que el firmware funcione igual que en la simulación de Wokwi y se comunique correctamente con ThingsBoard.

---

## 1. Voltaje de operación del ESP32 — lo que necesitás saber

El ESP32 opera internamente a **3.3V**. Esto es crítico para todas las conexiones:

- **Nunca conectar 5V directamente** a ningún pin GPIO del ESP32 — lo dañaría permanentemente
- El pin etiquetado `3V3` en la placa entrega exactamente 3.3V regulados — es el que vamos a usar para alimentar los potenciómetros
- El ADC del ESP32 (usado para leer los potenciómetros) tiene una resolución de 12 bits (0 a 4095) y mide voltajes de 0V a 3.3V

---

## 2. Por qué se eligieron estos pines específicos — ADC1 vs ADC2

El ESP32 tiene dos conversores ADC independientes:

- **ADC1**: pines GPIO32, GPIO33, GPIO34, GPIO35, GPIO36, GPIO39
- **ADC2**: pines GPIO0, GPIO2, GPIO4, GPIO12-15, GPIO25-27

**Restricción crítica:** el driver WiFi del ESP32 usa internamente el ADC2, lo que significa que ADC2 no se puede usar para lecturas analógicas mientras el WiFi está activo (limitación de hardware documentada por Espressif). Como este proyecto necesita WiFi permanentemente activo, los 3 potenciómetros deben conectarse exclusivamente a pines de ADC1.

Por eso se eligieron:

| Potenciómetro | Pin GPIO | Canal ADC | Tipo de pin |
|---|---|---|---|
| Humedad de suelo | GPIO34 | ADC1_CH6 | Solo entrada (input-only) |
| Temperatura | GPIO35 | ADC1_CH7 | Solo entrada (input-only) |
| Humedad ambiental | GPIO32 | ADC1_CH4 | Entrada/salida |

GPIO34 y GPIO35 son pines input-only (no pueden configurarse como salida), lo cual es ideal para sensores: no tienen resistencias pull-up/pull-down internas que puedan distorsionar la lectura analógica.

---


## 4. Conexión de los 3 potenciómetros — paso a paso

Cada potenciómetro es un componente de 3 terminales. Cualquier potenciómetro lineal estándar entre 1kΩ y 100kΩ funciona para esta aplicación (se usa como divisor de voltaje, no importa el valor exacto de resistencia):

### Potenciómetro 1 — Humedad de suelo

| Terminal del potenciómetro | Conectar a |
|---|---|
| Terminal izquierdo (extremo 1) | GND (cualquier pin GND del ESP32) |
| Terminal derecho (extremo 2) | 3V3 (pin de 3.3V del ESP32) |
| Terminal central (cursor/wiper) | GPIO34 |

### Potenciómetro 2 — Temperatura

| Terminal del potenciómetro | Conectar a |
|---|---|
| Terminal izquierdo | GND |
| Terminal derecho | 3V3 |
| Terminal central (wiper) | GPIO35 |

### Potenciómetro 3 — Humedad ambiental

| Terminal del potenciómetro | Conectar a |
|---|---|
| Terminal izquierdo | GND |
| Terminal derecho | 3V3 |
| Terminal central (wiper) | GPIO32 |

### Diagrama de conexión (vista esquemática)

```
        3V3 (ESP32)
         |
    +----+----+
    | POT 1   |  Terminal central -> GPIO34
    | (suelo) |
    +----+----+
         |
        GND

        3V3 (ESP32)
         |
    +----+----+
    | POT 2   |  Terminal central -> GPIO35
    | (temp)  |
    +----+----+
         |
        GND

        3V3 (ESP32)
         |
    +----+----+
    | POT 3   |  Terminal central -> GPIO32
    | (hum.amb)|
    +----+----+
         |
        GND
```

### Checklist de verificación antes de energizar

- [ ] Ningún potenciómetro tiene sus terminales extremos invertidos respecto a 3V3/GND (si los invertís, el potenciómetro sigue funcionando igual, solo invertiría la dirección del giro — no genera daño)
- [ ] El terminal central (wiper) de cada potenciómetro va exclusivamente al GPIO correspondiente — nunca a 3V3 ni GND directamente
- [ ] Ninguna conexión usa 5V — todo el sistema de sensado trabaja a 3.3V
- [ ] Los 3 GPIO usados (34, 35, 32) son todos de ADC1 — confirmado en la tabla de la Sección 2

---

## 5. Ajustando los potenciómetros para simular el comportamiento real de cada sensor

Aunque el firmware ya hace la conversión por software, es útil entender qué posición física del potenciómetro corresponde a qué condición simulada, para las pruebas de laboratorio (E2):

### Potenciómetro de humedad de suelo (GPIO34)

| Posición física | Voltaje aproximado | Lectura ADC aproximada | Humedad simulada |
|---|---|---|---|
| Extremo hacia GND | ~0V | ~0 | 100% (saturado de agua) — recortado al rango real del sensor, ver nota |
| Punto medio | ~1.65V | ~2048 | ~24% |
| Extremo hacia 3V3 | ~3.3V | ~4095 | 0% (seco) |

> Nota técnica: la conversión por software recorta los voltajes fuera del rango 1.0V–3.3V (el rango operativo real del sensor capacitivo v1.2 según su hoja de datos), por lo que voltajes entre 0V y 1.0V se interpretan igual que 1.0V (100% de humedad). Esto replica el comportamiento de saturación del sensor real.

### Potenciómetros de temperatura y humedad ambiental (GPIO35, GPIO32)

| Posición física | Voltaje aproximado | Temperatura simulada (GPIO35) | Humedad ambiental simulada (GPIO32) |
|---|---|---|---|
| Extremo hacia GND | ~0V | 10°C | 0% HR |
| Punto medio | ~1.65V | ~27.5°C | ~50% HR |
| Extremo hacia 3V3 | ~3.3V | 45°C | 100% HR |

---

## 6. Configuración final en config.h para hardware real

Antes de flashear, recordá cambiar estas líneas (a diferencia de la configuración usada en Wokwi):

```cpp
#define WIFI_SSID       "NombreDeSuHotspotReal"
#define WIFI_PASSWORD   "PasswordReal"
#define TB_HOST         "thingsboard.cloud"
#define TB_TOKEN        "EL_TOKEN_REAL_DEL_DISPOSITIVO"
```

No es necesario tocar ninguna otra constante (pines, rangos, prioridades) — son las mismas tanto para Wokwi como para hardware real.

---

## 7. Diferencias a tener en cuenta entre la simulación y el hardware real

| Aspecto | Wokwi (simulación) | Hardware real |
|---|---|---|
| Voltaje de los potenciómetros | Idéntico (3.3V, ADC 12 bits) | Idéntico |
| Ruido eléctrico del ADC | Mínimo o nulo | Presente — el firmware ya promedia 8 muestras por lectura para mitigarlo |
| WiFi | Red simulada Wokwi-GUEST | Red real del hotspot/router |
| Tiempo de arranque | Instantáneo | Puede tardar unos segundos más en estabilizar la conexión WiFi |
| LED | Simulado visualmente | LED físico real en GPIO2 |

Si en hardware real notás lecturas "saltarinas" o inestables en los gauges de ThingsBoard incluso con el potenciómetro quieto, es síntoma de ruido eléctrico — se puede aumentar el número de muestras promediadas en `leer_adc_promediado()` (actualmente 8) si fuera necesario, sin que esto afecte el resto de la arquitectura.
