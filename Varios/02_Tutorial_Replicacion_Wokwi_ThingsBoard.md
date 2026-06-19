# Tutorial — Cómo Replicar el Sistema Completo (Wokwi + ThingsBoard)

**Proyecto III — Taller de Sistemas Embebidos, I Semestre 2026**
**Autor:** Persona B (Comunicaciones y Modelado del Sistema)

Este tutorial documenta, paso a paso, todo lo necesario para reconstruir desde cero el entorno de simulación y nube que se usó para validar el firmware antes de pasarlo al hardware real.

---

## Parte 0 — Qué vas a necesitar antes de empezar

- Una cuenta en [wokwi.com](https://wokwi.com) (gratuita)
- Una cuenta en [thingsboard.cloud](https://thingsboard.cloud) (gratuita) — **importante:** usar `thingsboard.cloud`, no `demo.thingsboard.io`, ya que son instancias distintas con dispositivos y tokens independientes
- Los 3 archivos del firmware: `riego_esp32.ino`, `config.h`, `diagram.json`

---

## Parte 1 — Configurar ThingsBoard

### 1.1 Crear el dispositivo

1. Iniciá sesión en tu cuenta de ThingsBoard
2. Menú lateral → **Entities → Devices**
3. Botón **"+"** (arriba a la derecha) → **"Add new device"**
4. Completá:
   - Name: `ESP32_Riego`
   - Device profile: `default`
5. **Add**
6. Hacé clic en el dispositivo recién creado → pestaña **"Credentials"**
7. Copiá el **Access Token** — lo vas a necesitar en `config.h`

### 1.2 Crear el dashboard

1. Menú lateral → **Dashboards** → **"+"** → **"Create new dashboard"**
2. Nombre: `Riego Automatico IoT` → **Add**
3. Abrí el dashboard → botón **"Edit"** (lápiz, esquina inferior derecha)

### 1.3 Agregar los widgets

**Gauge — Humedad de suelo**
- Add widget → categoría `Gauges` → `Radial gauge`
- Datasource: Entity → `ESP32_Riego` → Key: `humedad_suelo`
- Min: `0`, Max: `100`

**Gauge — Temperatura**
- Mismo tipo de widget
- Key: `temperatura`
- Min: `10`, Max: `45` *(no usar 0–100, el rango real es distinto)*

**Gauge — Humedad ambiental**
- Mismo tipo de widget
- Key: `humedad_ambiente`
- Min: `0`, Max: `100`

**Value Card — Estado de la bomba**
- Categoría `Cards` → `Value card`
- Key: `bomba_estado` *(no usar `bomba_activa` — ver nota abajo)*

> **Nota importante:** el Value Card básico de ThingsBoard no siempre interpreta correctamente valores booleanos (`true`/`false`) y puede mostrar "N/A". Por eso el firmware publica un campo adicional de texto, `bomba_estado`, con los valores `"ENCENDIDA"` / `"APAGADA"`, que cualquier widget de texto puede mostrar sin configuración especial.

**Time-series chart — Historial**
- Categoría `Charts` → `Time series chart`
- Keys: `humedad_suelo`, `temperatura`, `humedad_ambiente`

**Round Switch — Control manual de la bomba**
- Categoría `Control widgets` → `Round switch`
- Target device: `ESP32_Riego`
- Pestaña Data → **"Method to set value"**: `setBomba`
- **No configurar** "Method to get value" (ver nota abajo)

**Slider — Ajuste de umbral**
- Categoría `Control widgets` → `Slider`
- Target device: `ESP32_Riego`
- Pestaña Settings → Min: `20`, Max: `80`
- Pestaña Data → en la acción **"On value change"**, configurar:
  - Action: `Execute RPC`
  - Method: `setUmbral`
  - **Parameters: `Function`** (no `Value` — ver explicación abajo)
  - En el editor de función que aparece, escribir:
    ```javascript
    return { value: value };
    ```
- **No configurar** "Method to get value"

> **Por qué "Function" y no "Value" en el slider:** la opción "Value" envía un valor **constante fijo** configurado una sola vez al crear el widget — si el campo queda vacío, siempre se envía lo mismo sin importar dónde esté el slider. La opción "Function" ejecuta una pequeña pieza de JavaScript que toma el valor *actual* del control (`value`, una variable que ThingsBoard inyecta automáticamente) y lo envuelve en la estructura `{value: ...}` que el firmware espera leer.

> **Por qué no configurar "Method to get value":** ese campo le pide al widget que consulte al dispositivo su valor actual al cargar la página (para mostrar la posición inicial correcta). Nuestro firmware no tiene una respuesta confiable y rápida para esa consulta dentro del entorno de simulación, lo que generaba errores de "Request timeout". Deshabilitarlo es la solución más simple: los controles funcionan perfectamente para *enviar* comandos, solo no muestran su estado previo al recargar la página (se puede inferir del Value Card y del LED real).

### 1.4 Crear la alarma de suelo seco (Alarm Rule)

ThingsBoard moderno permite crear alarmas sin tocar el editor visual de Rule Chains, usando un formulario dedicado:

1. Menú lateral → **Alarms** → pestaña **"Alarm rules"**
2. **"+"** → **"Create new alarm rule"**
3. **Sección General:**
   - Alarm type: `SueloSecoAlarm`
   - Entity type: `Device`
   - Target device: `ESP32_Riego`
4. **Sección Arguments** → **"Add argument"**:
   - Entity type: `Current entity`
   - Argument type: `Latest telemetry`
   - Time series key: `humedad_suelo`
   - Argument name: `humedad_suelo`
   - Default value: (dejar vacío)
   - **Add**
5. **Sección Trigger conditions** → **"Add trigger condition"**:
   - Severity: `Critical`
   - Add condition → Add argument filter:
     - Argument: `humedad_suelo`
     - Operation: `less than`
     - Static value: `40`
6. **Sección Clear rule** (condición inversa):
   - Argument: `humedad_suelo`
   - Operation: `greater than or equal`
   - Static value: `40`
7. **Add** (guardar toda la regla)

**Widget de alarmas en el dashboard:**
- Add widget → categoría `Alarm widgets` → `Alarms table`
- Entity: `ESP32_Riego`

---

## Parte 2 — Configurar Wokwi

### 2.1 Crear el proyecto

1. **wokwi.com** → **"+ New Project"** → **"ESP32"**
2. Wokwi crea automáticamente `sketch.ino` y `diagram.json` — vamos a reemplazar el contenido de ambos, sin crear archivos nuevos (Wokwi en el plan gratuito puede tener problemas de guardado con más de ~5 archivos)
3. Agregar un tercer archivo: botón **"+"** junto a las pestañas → nombrarlo `config.h`

> Mantener solo 3 archivos (`sketch.ino`, `config.h`, `diagram.json`) evita los problemas de guardado del plan gratuito de Wokwi.

### 2.2 Pegar el código

1. Pestaña `sketch.ino` → borrar todo → pegar el contenido completo de `riego_esp32.ino`
2. Pestaña `config.h` → pegar el contenido completo de `config.h`
3. Pestaña `diagram.json` → borrar todo → pegar el contenido completo de `diagram.json`

### 2.3 Editar config.h para Wokwi

```cpp
#define WIFI_SSID       "Wokwi-GUEST"
#define WIFI_PASSWORD   ""
#define TB_HOST         "thingsboard.cloud"
#define TB_TOKEN        "TU_TOKEN_REAL_AQUI"
```

> **Importante:** `Wokwi-GUEST` es una red WiFi simulada por Wokwi que sí tiene acceso real a internet en el plan gratuito, incluyendo conexiones MQTT salientes — no es necesario ningún plan de pago para que esto funcione.

### 2.4 Agregar librerías

Ícono de libro en la barra lateral de Wokwi → buscar e instalar:
- `PubSubClient` (por Nick O'Leary)
- `ArduinoJson` (por Benoit Blanchon, versión 6.x)

### 2.5 Verificar el diagrama de conexiones

Antes de correr, confirmá visualmente que cada uno de los 3 potenciómetros tiene **3 cables** saliendo (no 2): alimentación (rojo), tierra (negro), señal (color variable). Si falta el cable de señal, revisá que el `diagram.json` use los nombres de pin con el prefijo `D` (ej. `esp:D34`, no `esp:34`) — ese es el nombre correcto de pin en el part `wokwi-esp32-devkit-v1`.

### 2.6 Correr la simulación

Botón Play. El panel de Serial Monitor debería aparecer automáticamente debajo del esquemático (configurado vía el bloque `serialMonitor` del `diagram.json`).

---

## Parte 3 — Validación funcional completa

Ejecutá esta secuencia de pruebas, en orden, para confirmar que todo el sistema funciona de punta a punta:

1. **Conexión:** esperar a que el log confirme `WiFi conectado` y `Conectado a ThingsBoard`
2. **Telemetría llega a la nube:** en ThingsBoard → dispositivo `ESP32_Riego` → pestaña **"Latest telemetry"** → confirmar que aparecen `humedad_suelo`, `temperatura`, `humedad_ambiente`, `bomba_activa`, `bomba_estado` con valores recientes
3. **Gauges del dashboard se mueven:** girar cada potenciómetro y confirmar que el gauge correspondiente cambia
4. **Control automático:** bajar el potenciómetro de humedad de suelo por debajo del umbral (40% por defecto) → el LED debería encenderse solo
5. **Override manual:** tocar el Round Switch a OFF → el LED se apaga; esperar 10 segundos sin tocar nada → el LED debería volver a encenderse solo (el modo manual expira automáticamente)
6. **Cambio de umbral:** mover el slider a un valor alto (ej. 70) → bajar el potenciómetro de suelo a un valor intermedio (ej. 50%) que antes no activaba el riego → confirmar que ahora sí se activa (porque 50 < 70)
7. **Alarma:** bajar la humedad de suelo por debajo de 40% → confirmar que aparece la alarma `SueloSecoAlarm` en el dashboard en pocos segundos
8. **Resiliencia de red** *(prueba avanzada, requiere simular corte de WiFi)*: confirmar en el log que, ante una desconexión, SensorTask y ControlTask siguen operando con normalidad (el LED sigue respondiendo a la humedad) mientras WiFiMonitor reintenta la reconexión en segundo plano

---

## Parte 4 — Correspondencia con la división de tareas original (Persona B)

Según el documento de distribución de tareas, las responsabilidades asignadas a Persona B eran:

| # | Tarea asignada a Persona B | Estado |
|---|---|---|
| B1 | Implementar SensorTask (prioridad 5, lectura de potenciómetros, encolado en xTelemetry) | Completado — ver `sensor_task` en el firmware |
| B2 | Implementar MQTTTask (prioridad 2, publicación JSON, latencia <2s) | Completado — ver `mqtt_task` en el firmware |
| B3 | Definir y documentar el EventGroup compartido | Completado — `xEvento_Red` con 3 bits documentados |
| B4 | Diagrama BDD (Block Definition Diagram) | Pendiente de actualizar con la arquitectura de dos colas (ver nota abajo) |
| B5 | Pruebas RF4 y RF5 (latencia de publicación y RPC) | Verificado funcionalmente en Wokwi |

### Tareas adicionales realizadas por Persona B, fuera de su responsabilidad original

Para poder entregar un sistema integrado y verificado end-to-end antes de pasarlo a Persona A (quien tiene acceso al hardware físico), Persona B también implementó:

| Tarea (originalmente de Persona A) | Qué se hizo |
|---|---|
| A2 — ControlTask (prioridad 3) | Implementada completa, incluyendo lógica de override manual con expiración automática a los 10 segundos |
| A3 — WiFiMonitor (prioridad 4) | Implementada completa, con backoff exponencial (1s→2s→4s...→60s) |
| A4 — Diagrama IBD | No realizado por B; sigue pendiente para Persona A, aunque la estructura de pines/colas ya está documentada en este tutorial y en el documento técnico |
| A1 — Conexión de hardware físico | No aplica a Persona B (no tiene el ESP32 físico); documentado por separado para Persona A |

**Recomendación de coordinación con el equipo:** dado que Persona B ya implementó y verificó ControlTask y WiFiMonitor, se sugiere que Persona A se enfoque en: (1) la conexión física del hardware real, (2) la verificación de timing con osciloscopio/logs que pide el instructivo (RF1, RF3), y (3) el diagrama IBD actualizado — en vez de reimplementar tareas ya completas y probadas.

> **Nota sobre el diagrama BDD:** el diagrama BDD presentado en el E1 debe actualizarse para reflejar la arquitectura real de **dos colas separadas** (`xCola_Sensor` y `xCola_Telemetria`) en vez de una sola cola compartida que aparecía en la propuesta original, ya que esa fue una corrección de diseño necesaria descubierta durante la implementación (ver Sección 5 del documento técnico para la justificación).
