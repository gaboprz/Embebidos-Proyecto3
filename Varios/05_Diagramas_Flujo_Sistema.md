# Diagramas de Flujo — Sistema de Riego Automático IoT

**Proyecto III — Taller de Sistemas Embebidos, I Semestre 2026**

Estos diagramas explican el comportamiento del sistema de forma visual y simple, sin nombres de variables ni términos técnicos de código — pensados para acompañar la explicación oral durante la defensa.

---

## Diagrama 1 — Arquitectura completa del sistema (Edge a Cloud)

```mermaid
flowchart TD
    SENSORES["Sensores fisicos
    Humedad de suelo, temperatura,
    humedad ambiental"]:::hw
    PLACA["Microcontrolador ESP32
    Procesa las lecturas
    Decide si activar el riego"]:::hw
    ACTUADOR["Indicador de riego
    Se enciende cuando el
    sistema esta regando"]:::hw
    subgraph PROCESO["Procesamiento interno en tiempo real"]
        LECTURA["Lectura periodica
        Cada medio segundo"]:::proceso
        DECISION["Decision de riego
        Esta el suelo seco?"]:::proceso
        ENVIO["Envio a la nube
        Cada segundo"]:::proceso
        RED["Vigilancia de red
        Reconecta si se cae la senal"]:::proceso
    end
    NUBE["Plataforma en la nube
    ThingsBoard"]:::cloud
    PANEL["Panel de control
    Graficas, alertas y botones"]:::cloud
    PERSONA["Persona usuaria
    Observa y puede dar ordenes"]:::user

    SENSORES --> PLACA
    PLACA --> PROCESO
    DECISION --> ACTUADOR
    ENVIO -- "Internet" --> NUBE
    NUBE --> PANEL
    PANEL --> PERSONA
    PERSONA -- "Orden remota" --> NUBE
    NUBE -- "Comando" --> ENVIO

    classDef hw       fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef proceso  fill:#D6E4F7,stroke:#6EA8DE,color:#1A3A5C
    classDef cloud    fill:#E0DBFA,stroke:#7B70C0,color:#2A2060
    classDef user     fill:#F5DDD8,stroke:#C07060,color:#502018
```

**Como explicarlo:** el sistema tiene tres capas. Abajo esta el hardware fisico (sensores y el indicador de riego). En el medio esta el microcontrolador, que lee, decide y comunica. Arriba esta la nube, donde una persona puede ver los datos historicos y enviar ordenes de vuelta — por ejemplo, forzar el riego manualmente o cambiar el punto en que se considera "seco".

---

## Diagrama 2 — Ciclo de vida de una lectura (de sensor a nube)

```mermaid
flowchart TD
    A(["Cada 500 milisegundos"]):::start
    B["Leer los 3 sensores
    (humedad de suelo,
    temperatura, humedad ambiente)"]:::lectura
    C["Convertir la lectura cruda
    al valor real que tendria
    cada sensor fisico"]:::lectura
    D["Empaquetar los 3 valores
    en un solo paquete de datos"]:::lectura
    E{"La humedad del
    suelo esta por debajo
    del limite configurado?"}:::decision
    F["Activar el riego"]:::accion
    G["Mantener el riego apagado"]:::accion
    H["Guardar el paquete
    para enviarlo a la nube"]:::comunicacion
    I{"Ya paso el tiempo
    minimo desde el
    ultimo envio?"}:::decision
    J["Publicar el paquete
    en la plataforma en la nube"]:::comunicacion
    K["Esperar al proximo envio"]:::comunicacion

    A --> B --> C --> D
    D --> E
    E -- "Si" --> F
    E -- "No" --> G
    D --> H --> I
    I -- "Si" --> J
    I -- "No" --> K

    classDef start         fill:#E0DBFA,stroke:#7B70C0,color:#2A2060
    classDef lectura       fill:#D6E8F5,stroke:#5A9EC0,color:#1A3A50
    classDef decision      fill:#FEF0D0,stroke:#D4A030,color:#5C3A00
    classDef accion        fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef comunicacion  fill:#E4E0F5,stroke:#8B7FD0,color:#2A2060
```

**Como explicarlo:** cada medio segundo el sistema toma una "foto" del estado del suelo y el ambiente. Inmediatamente decide, de forma local, si hay que regar o no — esta decision nunca depende de internet. Por separado, una vez por segundo, ese mismo dato se intenta enviar a la nube para que quede visible en el panel de control.

---

## Diagrama 3 — Que pasa si se cae la conexion a internet

```mermaid
flowchart TD
    A(["La senal de
    internet se pierde"]):::evento
    B["El sistema detecta
    que no puede enviar datos"]:::evento
    C["Intenta reconectarse
    automaticamente, esperando
    cada vez un poco mas
    entre intento e intento"]:::recuperacion
    D["Mientras tanto, la lectura
    de sensores y el control
    del riego SIGUEN funcionando
    con total normalidad"]:::local
    E{"La senal
    volvio?"}:::decision
    F["Reconectar con
    la plataforma en la nube"]:::recuperacion
    G["Reanudar el envio
    normal de datos"]:::recuperacion

    A --> B --> C
    B -.-> D
    C --> E
    E -- "No todavia" --> C
    E -- "Si" --> F --> G

    classDef evento       fill:#F5DDD8,stroke:#C07060,color:#502018
    classDef recuperacion fill:#D6E4F7,stroke:#6EA8DE,color:#1A3A5C
    classDef local        fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef decision     fill:#FEF0D0,stroke:#D4A030,color:#5C3A00
```

**Como explicarlo:** esta es la prueba de resiliencia que pide el profesor. Cuando se corta la red, el sistema sigue regando exactamente igual — el riego nunca depende de internet. Lo unico que se pausa es el envio de datos a la nube, que se reintenta solo, esperando cada vez un poco mas entre intento e intento, hasta que la senal vuelve.

---

## Diagrama 4 — Como se reemplazan los sensores reales por potenciometros

```mermaid
flowchart LR
    subgraph REAL["Mundo real (sensor fisico)"]
        R1["Sensor de humedad
        en la tierra"]:::real
        R2["Genera un voltaje
        segun que tan humedo
        esta el suelo"]:::real
    end
    subgraph SIMULADO["En este proyecto"]
        S1["Potenciometro
        (perilla giratoria)"]:::simulado
        S2["Genera el mismo
        tipo de voltaje,
        controlado a mano"]:::simulado
    end
    COMUN["El microcontrolador
    mide el voltaje
    (no le importa si viene
    del sensor real o del
    potenciometro)"]:::comun
    CONVERSION["El mismo calculo
    convierte ese voltaje
    al valor real que tendria
    el sensor fisico"]:::conversion
    RESULTADO["Valor final
    (ej. 65% de humedad)"]:::resultado

    R2 --> COMUN
    S2 --> COMUN
    COMUN --> CONVERSION --> RESULTADO

    classDef real       fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef simulado   fill:#D6E8F5,stroke:#5A9EC0,color:#1A3A50
    classDef comun      fill:#FEF0D0,stroke:#D4A030,color:#5C3A00
    classDef conversion fill:#E4E0F5,stroke:#8B7FD0,color:#2A2060
    classDef resultado  fill:#D4EDF5,stroke:#5AACC5,color:#1A3C50
```

**Como explicarlo:** el potenciometro no es un sensor real, pero genera el mismo tipo de senal electrica (un voltaje variable) que generaria el sensor verdadero. El microcontrolador no distingue de donde viene la senal — simplemente mide un voltaje. Lo importante es que el calculo que convierte ese voltaje en un porcentaje de humedad fue disenado para replicar exactamente como se comportaria el sensor fisico real, segun su hoja de especificaciones.

---

## Diagrama 5 — Como se reparte el trabajo entre las distintas tareas internas

```mermaid
flowchart TD
    T1["Tarea 1 — Mas urgente
    Lee los sensores
    cada medio segundo,
    sin que nada la interrumpa"]:::critica
    T2["Tarea 2 — Urgencia media
    Decide si activar
    el riego"]:::media
    T3["Tarea 3 — Vigilancia
    Revisa si la red
    sigue funcionando"]:::vigilancia
    T4["Tarea 4 — Menos urgente
    Envia los datos
    a la nube"]:::baja

    NUCLEO1["Procesador — Mitad 1
    Dedicada a las tareas
    que NO dependen de internet"]:::nucleo
    NUCLEO2["Procesador — Mitad 2
    Dedicada a las tareas
    que SI dependen de internet"]:::nucleo

    T1 --> NUCLEO1
    T2 --> NUCLEO1
    T3 --> NUCLEO2
    T4 --> NUCLEO2

    classDef critica    fill:#F5DDD8,stroke:#C07060,color:#502018
    classDef media      fill:#FEF0D0,stroke:#D4A030,color:#5C3A00
    classDef vigilancia fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef baja       fill:#E0DBFA,stroke:#7B70C0,color:#2A2060
    classDef nucleo     fill:#D6E8F5,stroke:#5A9EC0,color:#1A3A50
```

**Como explicarlo:** el microcontrolador tiene dos "mitades" de procesamiento independientes. Las tareas que controlan el riego fisico se ejecutan en una mitad, completamente separadas de las tareas de comunicacion con internet, que viven en la otra mitad. Cada tarea ademas tiene un nivel de urgencia distinto: la lectura de sensores es la mas urgente de todas, y el envio de datos a la nube es la menos urgente — si algo tiene que esperar, que sea el envio a la nube, nunca el control fisico del riego.

---

## Diagrama 6 — Flujo de un comando remoto desde el panel de control

```mermaid
flowchart TD
    A(["La persona mueve
    un control en el panel
    (ej. cambia el limite
    de humedad, o fuerza
    el riego manualmente)"]):::start
    B["La plataforma en
    la nube envia la orden
    al microcontrolador"]:::cloud
    C["El microcontrolador
    recibe la orden"]:::recepcion
    D{"Que tipo
    de orden es?"}:::decision
    E["Actualizar el limite
    de humedad configurado"]:::accion
    F["Forzar el riego
    encendido o apagado
    por un tiempo limitado"]:::accion
    G["Despues de unos
    segundos, si fue una
    orden manual, el sistema
    vuelve solo al modo
    automatico"]:::recuperacion
    H["Confirmar a la nube
    que la orden se ejecuto"]:::cloud

    A --> B --> C --> D
    D -- "Cambiar limite" --> E --> H
    D -- "Forzar riego" --> F --> G
    F --> H

    classDef start       fill:#E0DBFA,stroke:#7B70C0,color:#2A2060
    classDef cloud       fill:#D6E4F7,stroke:#6EA8DE,color:#1A3A5C
    classDef recepcion   fill:#D6E8F5,stroke:#5A9EC0,color:#1A3A50
    classDef decision    fill:#FEF0D0,stroke:#D4A030,color:#5C3A00
    classDef accion      fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef recuperacion fill:#F5DDD8,stroke:#C07060,color:#502018
```

**Como explicarlo:** cuando alguien interactua con el panel de control (por ejemplo, un interruptor o una barra deslizante), esa orden viaja por internet hasta el microcontrolador, que la ejecuta y le confirma a la nube que todo salio bien. Si la orden fue "forzar el riego manualmente", esa accion dura solo unos segundos — despues, el sistema vuelve solo a decidir automaticamente segun la humedad real del suelo, para que nadie deje el riego encendido (o apagado) por error de forma indefinida.

---

## Diagrama 7 — Vista completa: hardware, codigo y nube juntos

```mermaid
flowchart TB
    subgraph HARDWARE["Hardware fisico"]
        H1["3 potenciometros
        (simulan los sensores)"]:::hw
        H2["LED indicador
        (simula la bomba de riego)"]:::hw
    end

    subgraph FIRMWARE["Codigo dentro del microcontrolador"]
        F1["Lectura y conversion
        de las 3 senales"]:::firmware
        F2["Logica de decision
        del riego"]:::firmware
        F3["Comunicacion
        con la nube"]:::firmware
        F4["Vigilancia
        de la conexion"]:::firmware
    end

    subgraph NUBE["ThingsBoard"]
        N1["Graficas en
        tiempo real"]:::cloud
        N2["Alertas automaticas
        cuando el suelo
        esta muy seco"]:::cloud
        N3["Controles remotos
        (interruptor y
        barra deslizante)"]:::cloud
    end

    H1 --> F1 --> F2 --> H2
    F1 --> F3
    F3 <--> N1
    F3 <--> N2
    F3 <--> N3
    F4 -. "vigila" .-> F3

    classDef hw       fill:#D4EDE7,stroke:#5DAF98,color:#1A4A3A
    classDef firmware fill:#D6E4F7,stroke:#6EA8DE,color:#1A3A5C
    classDef cloud    fill:#E0DBFA,stroke:#7B70C0,color:#2A2060
```

**Como explicarlo:** este es el resumen de todo el sistema en una sola imagen. El hardware genera senales, el codigo dentro del microcontrolador las interpreta y decide, y la nube permite visualizar todo y dar ordenes de vuelta. Las tres capas trabajan juntas, pero la decision de regar siempre se toma localmente en el microcontrolador — la nube es para visualizacion y control remoto opcional, nunca un requisito para que el riego funcione.
