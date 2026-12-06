# Prototipo de Cama Antisísmica (Zybo Z7)

**Asignatura:** Electrónica Digital II — Laboratorio (2026-2)  
**Universidad Nacional de Colombia**  

### Integrantes
* Ana Lucía Molina López
* Nicolás Ramírez González
* Diana Margarita Castillo

### Video de Demostración
> 🔗 **[Ver video de funcionamiento del sistema aquí](ENLACE_A_YOUTUBE_O_DRIVE)**

---

## Tabla de Contenido


---

## 1. Descripción del Problema y Objetivos

### Contexto y Motivación
Durante eventos sísmicos nocturnos en edificaciones de gran altura, el tiempo de reacción de los ocupantes se reduce drásticamente y la evacuación rápida resulta inviable o peligrosa frente a la caída de mampostería y colapsos parciales. Este proyecto propone un sistema de **refugio *en sitio* automatizado** que detecta aceleraciones sísmicas en el plano horizontal y despliega de forma inmediata una cubierta protectora.

### Objetivo General
Diseñar, implementar e integrar el prototipo a escala de una cama antisísmica de cierre activo sobre la tarjeta **Digilent Zybo Z7**, evaluando su tiempo de respuesta y funcionamiento mediante una plataforma de simulación vibratoria.

### Objetivos Específicos
* **Detección sísmica:** Adquirir y procesar datos de aceleración horizontal mediante el sensor triaxial **MPU6050** (interfaz I2C) discriminando umbrales de intensidad sísmica frente a vibraciones cotidianas.
* **Control híbrido (PS + PL):** Integrar al menos un núcleo **ARM Cortex-A9** (Zynq-7000) ejecutando software en **AMD Vitis** junto con lógica programable (**PL**) en **Vivado**.
* **Actuación y alerta:** Accionar el mecanismo de cierre rápido (servomotores / motores DC) y activar alertas visuales y sonoras (display de 7 segmentos **TM1637**, LEDs y buzzer) al superar el umbral crítico.
* **Validación experimental:** Verificar el comportamiento del sistema bajo distintos niveles de perturbación generados por una mesa vibratoria controlada.

---

## 2. Marco Teórico y Fundamentos de Hardware

Para facilitar la replicación de este prototipo, a continuación se detallan los principios de operación, protocolos de comunicación y consideraciones eléctricas de los módulos que integran el sistema.

---

### 2.1 Plataforma de Procesamiento: Digilent Zybo Z7 (Zynq-7000)
La tarjeta **Zybo Z7** se basa en el SoC (*System-on-Chip*) **Xilinx Zynq-7000**, el cual integra en un mismo encapsulado dos dominios complementarios:

1. **Processing System (PS — Procesador ARM Cortex-A9):**
   Es un procesador de arquitectura ARM capaz de ejecutar código secuencial en C/C++ (programado mediante **AMD Vitis**). Se encarga de las tareas de alto nivel: gestión de protocolos complejos (como I2C), procesamiento matemático (cálculo de magnitud de aceleración, calibración de peso) y toma de decisiones lógicas.
2. **Programmable Logic (PL — FPGA Artix-7):**
   Es una matriz de bloques lógicos configurables mediante lenguajes de descripción de hardware (**Verilog/VHDL** en **Vivado**). A diferencia del procesador, la FPGA ejecuta procesos en **paralelo real** con determinismo temporal estricto, ideal para generar señales PWM simultáneas, medir pulsos de microsegundos y controlar displays multiplexados sin sobrecargar la CPU.
3. **XADC (Xilinx Analog-to-Digital Converter):**
   Es un bloque analógico-digital dual de **12 bits** y hasta **1 MSPS** (*Mega Samples Per Second*) integrado dentro del silicio del Zynq. Permite leer señales analógicas externas a través del puerto **JXADC** de la Zybo Z7 y transferirlas directamente al procesador ARM o a la FPGA mediante buses internos.
   > ⚠️ **Nota de replicación (Niveles de voltaje):** Los pines digitales (Pmod) de la Zybo Z7 operan a **3.3 V** y no toleran 5 V directos. Por su parte, las entradas analógicas del puerto **JXADC** miden en un rango diferencial de **0 V a 1.0 V**; aplicar voltajes superiores satura la lectura o puede dañar el conversor.

---

### 2.2 Sensores y Acondicionamiento de Señal

#### A. Acelerómetro y Giroscopio Triaxial — MPU6050
* **Principio de funcionamiento:** Es una unidad de medición inercial (**IMU**) de 6 grados de libertad fabricada con tecnología **MEMS** (*Micro-Electro-Mechanical Systems*). Internamente posee estructuras capacitivas microscópicas que se desplazan ante una aceleración lineal, variando su capacitancia y generando una lectura digital proporcional en los ejes $X, Y, Z$ (expresada en unidades de gravedad, $g \approx 9.81\text{ m/s}^2$).
* **Comunicación:** Utiliza el bus serial síncrono **I2C** (líneas `SDA` y `SCL`) a 3.3 V, con dirección base `0x68` (cuando el pin `AD0` está a tierra). Entrega datos de 16 bits en complemento a dos por cada eje.

#### B. Sensor Ultrasónico de Distancia — HC-SR04
* **Principio de funcionamiento:** Opera por Tiempo de Vuelo (*Time-of-Flight*, ToF) acústico. Al recibir un pulso de disparo (por el pin Trig) de al menos 10 microsegundos, emite una ráfaga de 8 pulsos ultrasónicos a 40 kHz y pone en alto el pin Echo hasta recibir el rebote de la onda sonora.
* **Cálculo de distancia:** Sabiendo que la velocidad del sonido en el aire es aproximadamente 343 m/s, la distancia al objeto (presencia del usuario) se obtiene midiendo el ancho de pulso del pin echo en la FPGA:

* **Nota de replicación:** El HC-SR04 se alimenta a 5 V, por lo que su pin `ECHO` entrega 5 V. Es obligatorio usar un divisor de tensión o un *level shifter* antes de conectarlo a un pin de la Zybo Z7 (3.3 V).

#### C. Celda de Carga + Amplificador de Instrumentación AD620
* **Principio de la celda de carga:** Es un transductor electromecánico basado en **galgas extensiométricas** (*strain gauges*) dispuestas en configuración de **Puente de Wheatstone**. Cuando se aplica masa sobre la estructura de la cama, la deformación mecánica altera la resistencia eléctrica de las galgas, produciendo una diferencia de potencial muy pequeña (del orden de unos pocos **milivoltios**).
* **Acondicionamiento con AD620:** Debido a que el XADC no puede resolver variaciones de microvoltios directamente con buena relación señal-ruido, se utiliza el amplificador de instrumentación **AD620**, caracterizado por su alta impedancia de entrada y alto rechazo en modo común (**CMRR**). Su ganancia G se ajusta mediante una única resistencia externa (Rg) entre los pines 1 y 8 según la ecuación del fabricante: G = 1 + (49400/Rg).

* **Integración:** La señal amplificada (acondicionada al rango de 0V - 1V) ingresa al XADC de la Zybo Z7, permitiendo determinar si existen escombros en la cubierta de la cama luego de un terremoto.

---

### 2.3 Actuadores y Visualización

#### A. Servomotor — SG90
* **Principio de funcionamiento:** Es un actuador rotativo de posición con lazo de control interno (motor DC + caja reductora + potenciómetro de realimentación).
* **Control PWM:** Se controla mediante una señal de Modulación por Ancho de Pulso (**PWM**) con una frecuencia fija de **50 Hz** (período de $T = 20\text{ ms}$). El ángulo del eje ($0^\circ$ a $180^\circ$) depende del tiempo en alto ($t_{\text{on}}$) del pulso:
  * $t_{\text{on}} \approx 1.0\text{ ms}$ $\rightarrow$ Posición inicial ($0^\circ$ / cubierta abierta).
  * $t_{\text{on}} \approx 1.5\text{ ms}$ $\rightarrow$ Posición central ($90^\circ$).
  * $t_{\text{on}} \approx 2.0\text{ ms}$ $\rightarrow$ Posición final ($180^\circ$ / cubierta cerrada).
* **Nota de replicación:** Aunque la señal PWM de 3.3 V de la FPGA activa el control del servo sin problemas, la potencia (`VCC` 5 V) debe provenir de una fuente externa (regulador **LM2596**) compartiendo tierra común (`GND`) con la Zybo Z7.

#### B. Display de 7 Segmentos de 4 Dígitos — Módulo TM1637
* **Principio de funcionamiento:** Integra cuatro displays de 7 segmentos multiplexados junto con el circuito integrado controlador **TM1637**, que gestiona el barrido de dígitos y el control de brillo mediante PWM interno, ahorrando pines en la FPGA.
* **Protocolo de comunicación:** Emplea una interfaz serial síncrona de 2 hilos (`CLK` y `DIO`) similar a I2C pero **sin dirección de esclavo** y con transmisión de bits en orden **LSB-first** (bit menos significativo primero). Desde la PL (FPGA) se implementa una máquina de estados finitos (FSM) que genera las condiciones de *Start*, envío de comandos de configuración/datos, lectura de bit de reconocimiento (`ACK`) y *Stop*.

---

## 4. Hardware y Periféricos (PL - Vivado)

> **Idea para redactar:** *Detalla cada bloque IP o módulo HDL que creaste o instanciaste en Vivado, sus entradas/salidas y el archivo de restricciones `.xdc`.*

| Módulo / IP Block | Interfaz | Función en el Sistema |
| :--- | :--- | :--- |
| **ZYNQ7 Processing System** | MIO / AXI GP0 | Núcleo ARM Cortex-A9, controlador I2C para MPU6050 y UART de depuración. |
| **AXI GPIO (`axi_gpio_0`)** | AXI-Lite | Comunicación bidireccional entre el código en C (Vitis) y los módulos HDL en PL. |
| **Controlador PWM (`pwm_servo.v`)** | Pmod / Pines PL | Genera pulsos de 50 Hz (1 ms – 2 ms) para el despliegue rápido de la cubierta. |
| **Controlador Display (`tm1637_ctrl.v`)** | Pmod / Pines PL | Muestra en tiempo real el nivel de aceleración ($g$) o el estado (`SAFE` / `ALRT`). |
| **Periféricos On-Board Zybo Z7** | Switches / Botones / LEDs | `BTN0`: Reset del sistema; `BTN1`: Rearme/apertura manual tras evento; `SW0`: Modo prueba/calibración; `LEDs`: Estado de FSM. |

---

## 5. Software Embebido (PS - ARM / Vitis)

> **Idea para redactar:** *Explica la estructura de tu código en C/C++ dentro de Vitis (`main.c`, drivers I2C, lógica de decisión) sin pegar todo el archivo, sino mostrando la lógica clave.*

El firmware ejecutado en el núcleo ARM realiza el siguiente flujo continuo:
1. **Inicialización:** Configura `XIicPs`, `XGpio`, `XUartPs` y realiza la rutina de *wake-up* y calibración de *offset* en reposo del **MPU6050**.
2. **Adquisición y Procesamiento:** Lee los 6 bytes de aceleración ($A_x, A_y, A_z$) a una frecuencia de muestreo de `[X Hz]`, convierte los valores crudos según la sensibilidad seleccionada ($\pm 2g$ o $\pm 4g$) y evalúa la componente horizontal.
3. **Toma de Decisiones:**
   * **Nivel 0 (Normal):** $\vert{}a_{xy}\vert{} < U_{\text{alerta}}$ $\rightarrow$ Monitoreo pasivo, cubierta abierta.
   * **Nivel 1 (Precaución):** $U_{\text{alerta}} \le \vert{}a_{xy}\vert{} < U_{\text{crítico}}$ $\rightarrow$ Activación de alerta preventiva (LEDs/UART).
   * **Nivel 2 (Sismo Crítico):** $\vert{}a_{xy}\vert{} \ge U_{\text{crítico}}$ $\rightarrow$ Disparo inmediato de bandera `TRIGGER_CLOSE` vía AXI hacia la PL para cerrar la cápsula y activar la alarma sonora.

```c
// Fragmento representativo de la lógica de decisión en Vitis (main.c)
if (accel_horizontal_g >= UMBRAL_SISMICO_G) {
    XGpio_DiscreteWrite(&GpioPl, CANAL_COMANDO, CMD_CERRAR_CAPSULA);
    xil_printf("[ALERTA SISMICA] Aceleracion detectada: %d.%02d g -> Cerrando cubierta\r\n", ...);
}
