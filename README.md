# Prototipo de Cama Antisísmica (Zybo Z7)

**Asignatura:** Electrónica Digital II — Laboratorio (2026-2)  
**Universidad Nacional de Colombia**  

### Integrantes
* Ana Lucía Molina López
* Nicolás Ramírez González
* Diana Margarita Castillo

---

## Tabla de Contenido
1. [Descripción del Problema y Objetivos](#1-descripción-del-problema-y-objetivos)
2. [Marco Teórico y Fundamentos de Hardware](#2-marco-teórico-y-fundamentos-de-hardware)
3. [Arquitectura General del Sistema](#3-arquitectura-general-del-sistema)
4. [Hardware y Periféricos (PL - Vivado)](#4-hardware-y-periféricos-pl---vivado)
5. [Software Embebido (PS - ARM / Vitis)](#5-software-embebido-ps---arm--vitis)
6. [Pruebas y Resultados](#6-pruebas-y-resultados)
7. [Conclusiones](#7-conclusiones)
8. [Referencias](#8-referencias)
9. [Anexos](#9-anexos)

---

## 1. Descripción del Problema y Objetivos

### Contexto y Motivación
Durante eventos sísmicos nocturnos en edificaciones de gran altura, el tiempo de reacción de los ocupantes se reduce drásticamente y la evacuación rápida resulta inviable o peligrosa frente a la caída de mampostería y colapsos parciales. Este proyecto propone un sistema de **refugio *en sitio* automatizado** que detecta aceleraciones sísmicas en el plano horizontal y despliega de forma inmediata una cubierta protectora.

### Objetivo General
Diseñar, implementar e integrar el prototipo a escala de una cama antisísmica de cierre activo sobre la tarjeta **Digilent Zybo Z7** para verificar su funcionamiento mediante una plataforma de simulación vibratoria.

### Objetivos Específicos
* **Detección sísmica:** Adquirir y procesar datos de aceleración horizontal mediante el sensor triaxial **MPU6050** (interfaz I2C) discriminando umbrales de intensidad sísmica frente a vibraciones cotidianas.
* **Control híbrido (PS + PL):** Integrar al menos un núcleo **ARM Cortex-A9** (Zynq-7000) ejecutando software en **AMD Vitis** junto con lógica programable (**PL**) en **Vivado**.
* **Actuación y alerta:** Accionar el mecanismo de cierre rápido (servomotores / motores DC) y activar alertas visuales y sonoras (display de 7 segmentos **TM1637**, LEDs y buzzer) al superar el umbral crítico.
* **Validación experimental:** Verificar el comportamiento del sistema bajo distintos niveles de perturbación generados por una mesa vibratoria controlada.

---

## 2. Marco Teórico y Fundamentos de Hardware

Para facilitar la replicación de este prototipo, a continuación se detallan los principios de operación, protocolos de comunicación y consideraciones eléctricas de los módulos que integran el sistema. También puede encontrar la hoja de datos de cada uno de los módulos en este repositorio.

### 2.1 Plataforma de Procesamiento: Digilent Zybo Z7 (Zynq-7000)
La tarjeta **Zybo Z7** se basa en el SoC (*System-on-Chip*) **Xilinx Zynq-7000**, el cual integra en un mismo encapsulado dos dominios complementarios [1], [2]:

1. **Processing System (PS — Procesador ARM Cortex-A9):**
   Es un procesador de arquitectura ARM capaz de ejecutar código secuencial en C/C++ (programado mediante **AMD Vitis**). Se encarga de las tareas de alto nivel: gestión de protocolos complejos (como I2C), procesamiento matemático (cálculo de magnitud de aceleración, calibración de peso) y toma de decisiones lógicas.
2. **Programmable Logic (PL — FPGA Artix-7):**
   Es una matriz de bloques lógicos configurables mediante lenguajes de descripción de hardware (**Verilog/VHDL** en **Vivado**). A diferencia del procesador, la FPGA ejecuta procesos en **paralelo real** con determinismo temporal estricto, ideal para generar señales PWM simultáneas, medir pulsos de microsegundos y controlar displays multiplexados sin sobrecargar la CPU [1].
3. **XADC (Xilinx Analog-to-Digital Converter):**
   Es un bloque analógico-digital dual de **12 bits** y hasta **1 MSPS** integrado dentro del silicio del Zynq. Permite leer señales analógicas externas a través del puerto **JXADC** de la Zybo Z7 y transferirlas directamente al procesador ARM o a la FPGA mediante buses internos [1].
   > **Nota de replicación (Niveles de voltaje):** Los pines digitales (Pmod) de la Zybo Z7 operan a **3.3 V** y no toleran 5 V directos [2]. Por su parte, las entradas analógicas del puerto **JXADC** miden en un rango diferencial de **0 V a 1.0 V**; aplicar voltajes superiores satura la lectura o puede dañar el conversor [1].

### 2.2 Sensores y Acondicionamiento de Señal

#### A. Acelerómetro y Giroscopio Triaxial — MPU6050
* **Principio de funcionamiento:** Es una unidad de medición inercial (**IMU**) de 6 grados de libertad fabricada con tecnología **MEMS**. Internamente posee estructuras capacitivas microscópicas que se desplazan ante una aceleración lineal, variando su capacitancia y generando una lectura digital proporcional en los ejes $X, Y, Z$ [3].
* **Comunicación:** Utiliza el bus serial síncrono **I2C** (líneas `SDA` y `SCL`) a 3.3 V, con dirección base `0x68`. Entrega datos de 16 bits en complemento a dos por cada eje [3].

#### B. Sensor Ultrasónico de Distancia — HC-SR04
* **Principio de funcionamiento:** Opera por Tiempo de Vuelo (*Time-of-Flight*, ToF) acústico. Al recibir un pulso de disparo (Trig) de al menos 10 microsegundos, emite una ráfaga de 8 pulsos ultrasónicos a 40 kHz y pone en alto el pin Echo hasta recibir el rebote [4].
* **Cálculo de distancia:** La distancia al objeto se obtiene midiendo el ancho de pulso del pin Echo en la FPGA, sabiendo que la velocidad del sonido es ~343 m/s [4].
* **Nota de replicación:** El HC-SR04 se alimenta a 5 V, por lo que su pin `ECHO` entrega 5 V. Es obligatorio usar un divisor de tensión o un *level shifter* antes de conectarlo a un pin de la Zybo Z7 (3.3 V) [2].

#### C. Celda de Carga + Amplificador de Instrumentación AD620
* **Principio de la celda de carga:** Es un transductor basado en **galgas extensiométricas** en configuración de **Puente de Wheatstone**. La deformación mecánica altera la resistencia, produciendo una diferencia de potencial muy pequeña (milivoltios).
* **Acondicionamiento con AD620:** Se utiliza el amplificador de instrumentación **AD620** (alta impedancia de entrada y alto CMRR). Su ganancia G se ajusta con una resistencia externa (Rg) según la ecuación del fabricante: G = 1 + (49400/Rg) [5].
* **Integración:** La señal amplificada (0V - 1V) ingresa al XADC de la Zybo Z7 (VAUX14), permitiendo determinar si existen escombros o peso sobre la cama [1].

### 2.3 Actuadores y Visualización

#### A. Servomotor — SG90
* **Principio de funcionamiento:** Actuador rotativo de posición con lazo de control interno.
* **Control PWM:** Se controla con una señal PWM de **50 Hz** (período de 20 ms). El ángulo ($0^\circ$ a $180^\circ$) depende del tiempo en alto: ~1.0 ms (0°), ~1.5 ms (90°), ~2.0 ms (180°) [6].
* **Nota de replicación:** La señal PWM de 3.3 V de la FPGA activa el servo, pero la potencia (`VCC` 5 V) debe venir de una fuente externa compartiendo tierra común (`GND`) [2].

#### B. Display de 7 Segmentos de 4 Dígitos — Módulo TM1637
* **Principio de funcionamiento:** Integra cuatro displays multiplexados con el controlador **TM1637**, gestionando el barrido y brillo internamente.
* **Protocolo de comunicación:** Interfaz serial síncrona de 2 hilos (`CLK` y `DIO`) similar a I2C pero **sin dirección de esclavo** y con transmisión **LSB-first**. Se implementó un módulo RTL en la PL que genera las condiciones de *Start*, envío de datos, ACK y *Stop* [7].

#### C. Motor DC Motorreductor TT (3 V – 6 V)
* **Principio de funcionamiento:** Es un actuador electromecánico de corriente continua acoplado a una caja de engranajes rectos con relación de reducción 48:1 [8]. Esta transmisión disminuye las revoluciones por minuto (RPM) del eje interno mientras multiplica el torque mecánico de salida, permitiendo mover de forma controlada una cubierta adicional de protección [8].
* **Parámetros eléctricos y mecánicos clave:**
  * **Voltaje de operación:** $3\text{ V}$ a $6\text{ V}$ DC.
  * **Velocidad sin carga:** $\approx 120\text{ RPM}$ (a $3\text{ V}$) y entre $200$ y $250\text{ RPM}$ (a $6\text{ V}$).
  * **Torque de bloqueo:** $800\text{ gf}\cdot\text{cm}$ ($0.8\text{ kg}\cdot\text{cm}$) a $6\text{ V}$.
  * **Consumo de corriente:** $\approx 150\text{ mA}$ en vacío y hasta $1.1\text{ A} - 1.5\text{ A}$ con el eje trabado (*stall current*)[8].
* **Control y etapa de potencia:** Los motores requieren un modulo intermedio para conectarlos con la FPGA. El módulo intermedio es el L298N, este modulo controla el giro del motor mediante una serie de entradas digitales, estas entradas son amplificadas para alimentar a los motores adecuadamente.
* **Nota de replicación:** Los pines de la Zybo Z7 entregan apenas unos pocos miliamperios a $3.3\text{ V}$, por lo que nunca debe conectarse el motor directamente a la tarjeta. Se debe alimentar a través del driver utilizando una fuente externa regulada (módulo LM2596 ajustado entre $5\text{ V}$ y $6\text{ V}$) capaz de soportar picos de hasta $1.5\text{ A}$[8], manteniendo únicamente la tierra (`GND`) en común con la FPGA.

#### D. Driver Puente H Doble — Módulo L298N
* **Principio de funcionamiento:** El circuito integrado **L298N** es un controlador monolítico de doble puente H (*Dual Full-Bridge Driver*) diseñado para recibir señales lógicas de baja potencia y conmutar cargas inductivas de mayor voltaje y corriente, como motores DC y motores paso a paso.
* **Especificaciones eléctricas principales:**
  * **Voltaje de alimentación de potencia ($V_S$):** Hasta $5\text{ V}$ DC.
  * **Voltaje lógico ($V_{SS}$):** $5\text{ V}$ DC, compatible con niveles lógicos TTL (reconoce estado alto desde $\approx 2.3\text{ V}$ y estado bajo hasta $1.5\text{ V}$, lo que permite controlarlo directamente con las salidas de $3.3\text{ V}$ de la Zybo Z7).
  * **Capacidad de corriente:** Hasta $2\text{ A}$ por puente ($4\text{ A}$ DC totales), con protección interna contra sobretemperatura.
  * **Protección inductiva:** El módulo comercial incorpora 8 diodos de recuperación rápida (*flyback diodes*) que disipan los picos de tensión inversa generados al conmutar las bobinas del motor [9].
* **Lógica de control (Puente A / Puente B):**
  La velocidad se regula enviando una señal **PWM** al pin de habilitación (`ENA` o `ENB`), mientras que el sentido de giro y el frenado se determinan mediante los pines de entrada lógica (`IN1`/`IN2` o `IN3`/`IN4`):

| Habilitación (`ENA` / `ENB`) | Entrada 1 (`IN1` / `IN3`) | Entrada 2 (`IN2` / `IN4`) | Comportamiento del Motor |
| :---: | :---: | :---: | :--- |
| **1 (PWM)** | **1** | **0** | Giro en sentido directo (*Forward*) |
| **1 (PWM)** | **0** | **1** | Giro en sentido inverso (*Reverse*) |
| **1** | **0** / **1** | **0** / **1** *(Iguales)* | Frenado rápido (*Fast Motor Stop*) |
| **0** | **X** | **X** | Parada libre por inercia (*Free Running Stop*)[9] |


---

## 3. Arquitectura General del Sistema
### 3.1 Estructura Física y Mecánica del Prototipo
Para el primer acercamiento al diseño mecánico, se partió de un volumen rectangular base con dimensiones de **17 cm × 6 cm × 11 cm**. Esta geometría inicial sirvió como referencia espacial para distribuir los motores y demás componentes electrónicos en el interior de la estructura, garantizando que el cableado quedara oculto y protegido. 
A partir de esta base, se evolucionó hacia un modelo más refinado que incorpora las cavidades específicas para alojar cada elemento y contempla la ergonomía y el espacio necesario para simular al usuario. 

> **Nota de diseño:** Este diseño responde exclusivamente a las necesidades del prototipo experimental. En una implementación a escala real, la disposición de sensores como la galga extensiométrica no sería necesaria, ya que la estructura y los materiales de la cama real serían completamente diferentes.

<p align="center">
<img width="782" height="371" alt="{0CCB6F9A-B127-41BB-BDF9-D084A17F9D61}" src="https://github.com/user-attachments/assets/81ae6121-be24-4191-b6b3-36c991bb0cd4" />
<p>

<p align="center">
<img width="611" height="450" alt="{06E20A04-F985-4B40-8565-19DC7163986A}" src="https://github.com/user-attachments/assets/db71255c-e7d5-4c3c-bee1-335bacd3f811" />
<p>

<p align="center">
<img width="301" height="422" alt="{9986C7E6-2A74-48BD-963E-D79A83096D91}" src="https://github.com/user-attachments/assets/f1a1c64e-7e7e-4ed4-8174-4694bdeda253" />
<p>

<p align="center">
<img width="519" height="436" alt="{1BDD286B-E1B7-4725-A7D1-C32D0437789C}" src="https://github.com/user-attachments/assets/e81eaac5-d890-4919-bdb3-5b570677ba51" />
<p>

### 3.2 Estructura Híbrida
El sistema se basa en una arquitectura híbrida (Hardware/Software) aprovechando las capacidades del SoC Zynq-7000.
*   **Processing System (PS):** El procesador ARM se encarga de la lógica de control, la comunicación I2C con el MPU6050, el procesamiento matemático (filtros y umbrales) y la gestión de la máquina de estados del sistema. Se programa en C usando Vitis.
*   **Programmable Logic (PL):** La FPGA se encarga de las tareas de tiempo estricto y paralelismo. Genera las señales PWM para los servomotores (usando AXI Timers), procesa la señal del sensor ultrasónico y gestiona el protocolo del display TM1637.
*   **Comunicación PS-PL:** Se realiza a través del **AXI Interconnect**, mapeando los periféricos de la FPGA a direcciones de memoria específicas que el procesador ARM puede leer y escribir.

---

## 4. Hardware y Periféricos (PL - Vivado)

El diseño en Vivado se estructuró mediante un *Block Design* (Diagrama de Bloques) donde se instancian los IPs de Xilinx y los módulos HDL personalizados (RTL), interconectados a través del bus AXI.

<p align="center">
<img width="1000" height="643" alt="{A83B7122-E369-4D11-89D4-50D7C646B939}" src="imagenes/diagrama 1.png" />
<p>

<p align="center">
<img width="1000" height="643" alt="{A83B7122-E369-4D11-89D4-50D7C646B939}" src="imagenes/diagrama 2.png" />
<p>

### 4.1 Bloques Principales del Sistema
| Módulo / IP Block | Interfaz | Función en el Sistema |
| :--- | :--- | :--- |
| **ZYNQ7 Processing System** | MIO / AXI GP0 | Núcleo ARM Cortex-A9. Ejecuta el código en C, controla la UART de depuración y expone el bus maestro AXI. |
| **Processor System Reset** | RTL | Genera las señales de reset sincronizadas para todos los periféricos del bus AXI y la lógica PL. |
| **AXI Interconnect** | AXI | Conecta el puerto maestro del Zynq con los 7 esclavos (GPIOs, Timers, XADC) mediante el protocolo AXI4-Lite. |
| **AXI GPIO (`axi_gpio_0`)** | AXI-Lite | Canal 1: 4 LEDs de la placa. Canal 2: 3 botones externos (Pmod JC) para ABRIR, PRUEBA y RESET. |
| **AXI GPIO (`axi_gpio_1`)** | AXI-Lite | Canal 1: Control de los motores DC (4 bits hacia el puente H). |
| **AXI GPIO (`axi_gpio_2`)** | AXI-Lite | Pines bidireccionales (con IOBUF) para emular el protocolo I2C del MPU6050 (SCL/SDA). |
| **AXI GPIO (`axi_gpio_3`)** | AXI-Lite | Canal 1: Datos de 32 bits para el display. Canal 2: Lectura del sensor ultrasónico. |
| **AXI Timer (`axi_timer_0`)** | AXI-Lite | Generación de la señal PWM de 50 Hz para el Servo 1 (Pmod JE1). |
| **AXI Timer (`axi_timer_1`)** | AXI-Lite | Generación de la señal PWM de 50 Hz para el Servo 2 (Pmod JE2). |
| **XADC Wizard (`xadc_wiz_0`)** | AXI-Lite | Lectura del canal analógico diferencial VAUX14 (VP/VN) para la galga extensiométrica. |
| **RTL `display_tm1637_4d_0`** | Pines PL | Máquina de estados que implementa el protocolo serial (CLK/DIO) para el display de 7 segmentos. |
| **RTL `us_1_0`** | Pines PL | Módulo de captura/medición para el sensor ultrasónico (genera Trigger y mide el ancho de Echo). |

### 4.2 Mapa de Direcciones (Address Editor)
El procesador ARM se comunica con los periféricos de la FPGA mediante las direcciones asignadas en el *Address Editor*:

<img width="959" height="381" alt="{EEB5D422-DC1F-4CE1-8A41-2C3F372D0407}" src="https://github.com/user-attachments/assets/a139f9b3-5046-4569-93f6-d6dce9a9fba4" />

| Periférico | Dirección Base | Rango | Función en el Sistema |
| :--- | :--- | :--- | :--- |
| `axi_gpio_0` | `0x4120_0000` | 64K | LEDs y Botones (JC) |
| `axi_gpio_1` | `0x4121_0000` | 64K | Motores (Puente H) |
| `axi_gpio_2` | `0x4122_0000` | 64K | MPU6050 (I2C bit-banging) |
| `axi_gpio_3` | `0x4123_0000` | 64K | Display TM1637 y Ultrasonido |
| `axi_timer_0` | `0x4280_0000` | 64K | PWM Servo 1 |
| `axi_timer_1` | `0x4281_0000` | 64K | PWM Servo 2 |
| `xadc_wiz_0` | `0x43C0_0000` | 64K | Galga (VAUX14) |

### 4.3 Top-Level Wrapper (`intento1_wrapper.v`)
El wrapper generado por Vivado conecta los puertos físicos de la Zybo Z7 con el Block Design. Se destacan:
*   **Señales del PS:** Se exponen los puertos de memoria DDR, relojes y MIO (`FIXED_IO_*`).
*   **Señales del PL:** 
    *   `leds_4bits_tri_o` / `btns_4bits_tri_i`: LEDs y botones.
    *   `motors_4bits_tri_o_tri_o`: Conexión al puente H.
    *   `servo1_pwm` / `servo2_pwm`: Salidas de los AXI Timers.
    *   `MPU6050_tri_io`: Pines bidireccionales (con buffers `IOBUF` instanciados en el wrapper).
    *   `tm_clk` / `tm_dio`: Salidas hacia el display TM1637.
    *   `Vaux14_0_v_p` / `v_n`: Entradas analógicas diferenciales del XADC.

---

## 5. Software Embebido (PS - ARM / Vitis)

El firmware desarrollado en C implementa un lazo de control principal (*polling*) con una base de tiempo de 1 ms. Esto permite manejar de forma no bloqueante los actuadores, los tiempos de espera y la lectura de sensores, evitando el uso de retardos (`delay`) que congelarían el sistema. A continuación, se describen las partes más importantes del código implementado:

### 5.1 Lazo Principal y Arquitectura No Bloqueante

El corazón del programa es un bucle `while(1)` que se ejecuta cada 1 milisegundo. Dentro de este bucle, se utilizan contadores (`t_btn`, `t_led`, `t_srv`, `t_acel`) para ejecutar tareas a diferentes  frecuencias (ej. leer el acelerómetro cada 50 ms, actualizar LEDs cada 250 ms).

```c
while (1) {
    /* ---- Movimientos (cada 1 ms la cúpula, cada 10 ms los servos) ---- */
    cup_listo = cupula_paso();
    if (++t_srv >= SERVO_PASO_MS) {
        t_srv     = 0;
        srv_listo = servos_paso();
    }
    
    // ... (Lógica de sensores y botones) ...

    usleep(1000); // Base de tiempo de 1 ms
}
```
### 5.2 Máquina de Estados y Control de Actuadores
El sistema define cuatro estados principales para la cama: ABIERTO, CERRANDO, CERRADO y ABRIENDO. Las funciones cerrar() y abrir() configuran los objetivos de los servos y la dirección de giro de los motores DC. Para evitar picos de corriente que puedan reiniciar la FPGA, los servos no se mueven de golpe, sino que la función servos_paso() los desplaza gradualmente (de 6 en 6 grados cada 10 ms).

```c
enum { ABIERTO, CERRANDO, CERRADO, ABRIENDO };
static uint32_t estado = ABIERTO;

static void cerrar(void) {
    estado = CERRANDO;
    servos_objetivo(SERVO1_CERRADO, SERVO2_CERRADO);
    cupula_mover(CUPULA_CERRAR, T_CUPULA_MS); // Mueve motores DC
}

/* Control gradual de los servos para evitar picos de corriente */
static uint32_t servos_paso(void) {
    // ... lógica de incremento/decremento ...
    if (p < o) {
        p = (o - p > SERVO_PASO) ? p + SERVO_PASO : o;
    } else if (p > o) {
        p = (p - o > SERVO_PASO) ? p - SERVO_PASO : o;
    }
    if (p != servo_pos[i]) {
        servo_pos[i] = p;
        servo_angulo(SERVO_BASE[i], p); // Escribe en el AXI Timer
    }
}
```

### 5.3 Adquisición y Procesamiento del Acelerómetro (MPU6050)
El acelerómetro se lee cada 50 ms. Para filtrar ruidos y evitar falsos positivos, el sistema implementa una "ventana" de observación: toma 10 lecturas y guarda el pico máximo. Cada medio segundo (al completar las 10 lecturas), ese pico se compara con los umbrales para determinar el nivel de sismo (1 a 5).

```c
// Dentro del bloque if (++t_acel >= ACEL_MS ...)
if (mpu_leer_cms2(&a)) {
    fallas = 0;
    if (a > pico) pico = a; // Guarda el pico de la ventana
    
    if (++n_lect >= LECTURAS_VENTANA) {
        acel_vent = pico;
        nivel     = nivel_de(pico); // Calcula nivel 1..5 según UMBRAL_NIVEL[]
        pico      = 0;
        n_lect    = 0;
    }
}

// Función que asigna el nivel según la aceleración (cm/s²)
static uint32_t nivel_de(uint32_t acel) {
    uint32_t n, nivel = NIVEL_MIN;
    for (n = NIVEL_MIN + 1u; n <= NIVEL_MAX; n++) {
        if (acel >= UMBRAL_NIVEL[n]) nivel = n;
    }
    return nivel;
}
```
### 5.4 Seguridad Crítica: Galga y Bloqueo (Anti-aplastamiento)
La celda de carga (leída vía XADC) actúa como un seguro de vida. Si la cama se está cerrando o ya está cerrada, y la galga detecta peso (ej. una persona o escombros), se activa la bandera bloqueado. Esta bandera impide que los botones de ABRIR o PRUEBA funcionen, garantizando que la cúpula no aplaste a nadie.

```c
/* ---- Galga: con la cama cerrada, el peso bloquea la apertura ---- */
adc_actualizar();
peso = adc_alerta(); // Devuelve 1 si hay peso

if (peso && estado != ABIERTO && !bloqueado) {
    bloqueado = 1;
    prueba    = 0; // Cancela prueba automática
    xil_printf("BLOQUEADO: la galga detecta peso (%d mV)\r\n", (int)adc_mV());
}

/* ---- Botón ABRIR (Con protecciones) ---- */
if ((pulsados & BTN_ABRIR) && (estado == CERRADO || estado == CERRANDO)) {
    if (bloqueado || peso) {
        xil_printf("ABRIR ignorado: bloqueado por la galga\r\n");
    } else {
        abrir(); // Solo se ejecuta si no hay peso
    }
}

```
### 5.5 Control de Periféricos (Display TM1637 y Botones)
Botones: Se implementa una detección de flanco de subida (pulsados = ahora & ~prev) para que una sola pulsación ejecute una acción, sin importar cuánto tiempo se mantenga presionado el botón.

Display TM1637: El código C formatea los datos y los envía al registro del GPIO. La FPGA (módulo RTL) se encarga de convertir ese dato a la señal serial para el display. El formato es [nivel][aceleración], con soporte para apagar ceros a la izquierda y mostrar guiones en caso de bloqueo.

```c
/* Detección de flanco de subida para los botones */
uint32_t ahora    = BUTTON_REG & BTN_MASCARA;
uint32_t pulsados = ahora & ~prev; 
prev  = ahora;

/* Formateo para el display (ej. Nivel 3, Aceleración 125 -> "3125") */
static void display_mostrar(uint32_t nivel, uint32_t acel) {
    uint32_t c, d, u;
    if (acel > 999u) acel = 999u;
    
    c = acel / 100u;
    d = (acel / 10u) % 10u;
    u = acel % 10u;

    if (c == 0u) { // Apaga ceros a la izquierda
        c = DIG_APAGADO;
        if (d == 0u) d = DIG_APAGADO;
    }
    
    // Escribe en el registro GPIO3 (4 bits por dígito)
    DISPLAY_REG = (nivel << 12) | (c << 8) | (d << 4) | u;
}

/* Mostrar bloqueo parpadeante */
if (bloqueado && parpadeo) {
    display_codigo(DIG_GUION, DIG_GUION, DIG_GUION, DIG_GUION); // "----"
} else {
    display_mostrar(nivel, acel_vent);
}
```
### 5.6 Configuración de PWM para Servos (AXI Timers)
Para los servos SG90, se requiere una señal de 50 Hz (período de 20 ms). El código calcula los ticks del reloj del sistema (50 MHz) necesarios para generar pulsos entre 500 us (0°) y 2500 us (180°) y los escribe directamente en los registros del AXI Timer.

```c
#define CLK_HZ        50000000u
#define PERIOD_US     20000u        /* 20 ms -> 50 Hz */
#define US_TO_TICKS(us)  ((CLK_HZ / 1000000u) * (us))

static void servo_init(uint32_t base, uint32_t grados) {
    const uint32_t cfg = TCSR_UDT | TCSR_GENT | TCSR_ARHT | TCSR_PWMA;
    
    TCSR0(base) = 0;
    TCSR1(base) = 0;
    TLR0(base)  = US_TO_TICKS(PERIOD_US) - 2u; // Configura el período
    servo_angulo(base, grados);                // Configura el ancho de pulso
    TCSR0(base) = TCSR_LOAD;
    TCSR1(base) = TCSR_LOAD;
    TCSR0(base) = cfg | TCSR_ENT; // Habilita el Timer en modo PWM
    TCSR1(base) = cfg | TCSR_ENT;
}
```
## 6. Pruebas y Resultados

Para garantizar el correcto funcionamiento del sistema integral, se realizó una metodología de pruebas unitarias, verificando cada subsistema (sensores y actuadores) de forma independiente antes de la integración final.

### 6.1 Pruebas de Comunicación y Sensado: Acelerómetro MPU6050
Dado que el diseño en Vivado no utiliza un controlador I2C por hardware, se implementó la comunicación mediante **Bit-Banging** (manipulación directa de los pines GPIO desde Vitis).
*   **Simulación de Open-Drain:** Para emular el comportamiento del bus I2C, se configuró el pin como salida y se escribió un 0 lógico para enviar un estado LOW. Para enviar un HIGH, el pin se configuró como entrada (alta impedancia), permitiendo que las resistencias *pull-up* físicas del módulo elevaran el voltaje a 3.3V.
*   **Prueba de lectura (`WHO_AM_I`):** Se ejecutó una rutina para leer el registro `0x75` del sensor. El sistema recibió exitosamente el valor `0x68`, confirmando que el sensor estaba conectado y respondiendo.
*   **Prueba de configuración:** Se escribió en el registro `0x6B` para despertar el sensor (quitando el modo *Sleep*) y en el registro `0x1C` para configurar el rango del acelerómetro a ±2g.
*   **Resultado:** La conversión de los datos crudos de 16 bits (combinando bytes High y Low de los ejes X e Y) a mili-gravedades (`mg`) mediante la fórmula `(valor * 1000) / 16384` arrojó lecturas coherentes con la gravedad terrestre.

### 6.2 Prueba del Sensor Ultrasónico (HC-SR04)
Para el control de presencia del ocupante, se optó por implementar la lógica en hardware (Verilog) en lugar de software, debido a que es más sencillo de manejar por hardware. Debido a que el sensor requiere pulsos del orden de los microsegundos y mediciones del mismo orden, es más practico usar hardware debido a su capacidad de procesamiento en paralelo. Dado que en software todo el programa se ejecuta en serie, intentar introducir estos tiempos tan cortos puede generar retardos o bloquear el procesador.

Como se indico en el marco teórico, el sistema envía pulsos y espera a que el valor de `Echo` cambie para determinar la distancia. El objetivo no es medir una distancia exacta sino detectar la presencia de un objeto en un rango de 2 cm a 7 cm. Si la señal de Echo se apaga después de cierto tiempo (dado por el datasheet), puede indicar que la onda nunca regreso y por esa razón no hubo objeto que detectar.

### 6.3 Prueba de la Báscula (Celda de Carga + AD620 + XADC)
Se integró una báscula experimental utilizando una celda de carga basada en galgas extensiométricas (Puente de Wheatstone) y un amplificador de instrumentación AD620N con una ganancia configurada de 100x para elevar la señal de los microvoltios a un rango legible por la FPGA.
- Adquisición: La señal acondicionada se direccionó a las entradas diferenciales del bloque XADC de la Zynq.
Lógica de seguridad: En el software (Vitis), se escaló la lectura digital y se fijó un límite operativo preventivo de 500 mV. A su vez, dicho limite indica que hay escombros sobre la cama y las compuertas no se pueden abrir.
Aunque la báscula se probó a nivel de código, durante las etapas finales de prueba del prototipo se quemó el amplificador de instrumentación de la báscula. Por esta razón, finalmente no fue posible implementar su funcionamiento en el prototipo ni utilizar directamente el código desarrollado. Sin embargo, este se conservó en el proyecto con el propósito de facilitar su correcta implementación en el futuro. Mientras tanto, para evitar fallos en el sistema y evitar que la Zybo captara señales de ruido, se estableció un valor de peso constante.

### 6.4 Pruebas de Actuadores (Servomotores y Motores DC)
Se validó la generación de señales y el control lógico de los movimientos.
- Servomotores (SG90): Se configuraron los bloques AXI Timer en modo PWM para generar una señal de 50 Hz. Las pruebas confirmaron que variando los ciclos de reloj en los registros TLR (entre 500 µs y 2500 µs), los servos se posicionan correctamente a 0° y 180°.
- Motores DC (Puente H L298N): Se probó la lógica de control escribiendo en los 4 bits del axi_gpio_1. Se verificó que las combinaciones lógicas 01 y 10 hacen girar los motores en sentidos opuestos, y 00 los detiene, evitando cuidadosamente el estado 11 (cortocircuito).
- Mapeo de pines y control (Prueba de integración):
Se asignaron pines físicos con estándar LVCMOS33 (3.3V) para evitar daños en la FPGA:
servo1_pwm y servo2_pwm: Pmod JE (Pines V12 y W16).
motors_4bits_tri_o: Pmod JD (Pines T14, T15, P14, R14 conectados a IN1-IN4 del L298N).
Se implementó un lazo de muestreo cada 20 ms para evitar rebotes mecánicos. La lógica en C (Vitis) diferenciaba entre botones por flanco (para mover servos alternando entre 0° y 180°) y por nivel (para mantener los motores girando mientras el botón estuviera presionado), reflejando el estado de cada actuador en los LEDs de la placa (LED0 a LED3).

### 6.5 Pruebas del display
El display se comprobó en conjunto con el acelerómetro. Para su programación, se optó por reutilizar un código empleado en laboratorios anteriores. Dicho código simplemente se modificó para adaptarlo a las necesidades del proyecto. Como originalmente estaba desarrollado en Icarus Verilog (Iverilog), se decidió mantener el mismo lenguaje. Por esta razón, se implementó otro bloque RTL en el diagrama principal de Vivado.

### 6.6 Pruebas de Integración Final 

Acontinuación se presentan los video demostrativos del funcionamiento de prototipo final:


Y además, puede descargar el proyecto de vitis y vivado en el archivo [final.zip](final.zip).

## 7. Conclusiones

El desarrollo del prototipo permitió validar la arquitectura híbrida del Zynq-7000 para sistemas de respuesta rápida. A continuación, se presentan las conclusiones principales y las limitaciones encontradas durante la fase de integración:

1.  **Integración PS+PL exitosa:** El uso del SoC Zynq-7000 demostró ser altamente eficiente. Mientras el procesador ARM gestionaba la lógica de estados y la comunicación I2C emulada por software, la FPGA garantizó la generación de PWM exacto, la lectura del ultrasónico por hardware (Verilog) y la multiplexación del display sin latencias.
2.  **Robustez en la seguridad (Lógica de Software):** La programación de una doble capa de seguridad (detección de presencia por ultrasonido + bloqueo por peso con la galga) demostró ser efectiva en simulación de software, garantizando que la cúpula no se abra de forma accidental si hay peso sobre ella (límite de 500 mV).
3.  **Arquitectura de software no bloqueante:** El diseño del firmware en Vitis mediante un lazo de 1 ms y máquinas de estado permitió controlar los servos de forma suave (evitando picos de corriente), gestionar los tiempos de los motores y leer los sensores en tiempo real.


### 7.1 Limitaciones Encontradas y Trabajo Futuro

Durante la fase final de pruebas y la presentación del prototipo, se identificaron los siguientes aspectos técnicos que limitaron el alcance de la demostración y que deben ser abordados en futuras iteraciones:

*   **Falla en los botones externos (Pmod JC):** Aunque la arquitectura en Vivado y el código en C (detección de flanco) se diseñaron para operar con los botones externos de apertura, prueba y reset, estos no funcionaron durante la integración final. Se requiere revisar el *debounce* por hardware, la asignación de pines físicos o el nivel de voltaje de las señales para corregir esta falla en la siguiente versión.
*   **Integración del puerto USB en el diseño mecánico:** El modelo físico de la cama (17x6x11 cm) no contempló una salida o cavidad para el puerto USB de la Zybo Z7. Esto limitó la capacidad de mantener una conexión serial constante con un computador para monitorear las variables en tiempo real (UART) durante las pruebas dinámicas. Como trabajo futuro, se recomienda rediseñar la estructura para permitir el acceso a los puertos de depuración sin necesidad de desarmar el prototipo.
*   **Demostración de la Galga en la presentación final:** A pesar de que el circuito de acondicionamiento (AD620) y la lectura del XADC fueron validados de forma independiente en pruebas previas, la galga no logró mostrarse en funcionamiento durante la presentación final. Esto se debió posiblemente a ruido electromagnético en la etapa analógica o a un problema de acople mecánico en la celda de carga en el momento de la prueba. Es indispensable implementar un filtro analógico adicional (o un filtro digital en C) y realizar una calibración estática rigurosa antes del montaje final.
*   **Complejidad en la gestión del cableado:** La alta densidad de conexiones físicas mediante *jumpers* entre los múltiples módulos (sensores, drivers de potencia y la FPGA) representó un reto significativo. Durante la integración, fue necesario reconectar y verificar el sistema en más de dos ocasiones debido a falsos contactos, ruidos en las señales y cruces de cables. Como trabajo futuro, se concluye que es indispensable migrar de este prototipado con *jumpers* a un diseño de **PCB (Printed Circuit Board)** o a un arnés de cables estructurado. Esto mejoraría la confiabilidad eléctrica del sistema, reduciría el ruido electromagnético y disminuiría drásticamente los tiempos de depuración física.
## 8. Referencias
[1] Xilinx Inc., Zynq-7000 SoC Technical Reference Manual, UG585, v1.12.1, 2018. [En línea]. Disponible en: https://docs.xilinx.com/v/u/en-US/ug585-Zynq-7000-TRM

[2] Digilent Inc., Zybo Z7 Board Reference Manual, 2022. [En línea]. Disponible en: https://digilent.com/reference/programmable-logic/zybo-z7/reference-manual

[3] [Ver PDF](Datasheets/MPU6050.PDF) InvenSense Inc., MPU6050 Datasheet (PDF) - TDK Electronics. [En línea]. Disponible en: https://www.alldatasheet.com/datasheet-pdf/view/1132809/TDK/MPU6050.html

[4] [Ver PDF](Datasheets/HC-SR04.PDF) Multicomp PRO, HC-SR04 Datasheet (PDF). [En línea]. Disponible en: https://www.alldatasheet.com/datasheet-pdf/view/2216428/MULTICOMP/HC-SR04.html

[5] [Ver PDF](Datasheets/AD620.PDF) Analog Devices, AD620 Datasheet (PDF). [En línea]. Disponible en: https://www.alldatasheet.com/datasheet-pdf/view/48090/AD/AD620.html

[6] [Ver PDF](Datasheets/SG90.pdf) Tower Pro, SERVO MOTOR SG90 DATA SHEET. [En línea]. Disponible en: https://microcontrollerstech.com/wp-content/uploads/2025/11/sg90_datasheet.pdf

[7] [Ver PDF](Datasheets/tm1637) Titan Micro Electronics, TM1637 LED drive control special circuit Datasheet. [En línea]. Disponible en: https://github.com/revolunet/tm1637/blob/master/datasheet-en.pdf

[8] [Ver PDF](Datasheets/Motorreductor.pdf) Mechatronic STORE CL, Motor DC Motorreductor Amarillo con caja reductora 3V a 6V. [En línea]. Disponible en: https://www.mechatronicstore.cl/wp-content/uploads/fichas-tecnicas/motor-dc-motorreductor-amarillo-con-caja-reductora-4376-r1.pdf

[9] [Ver PDF](Datasheets/L298N.PDF) STMicroelectronics, L298N Datasheet (PDF). [En línea]. Disponible en: https://www.alldatasheet.com/datasheet-pdf/view/22440/STMICROELECTRONICS/L298N.html
