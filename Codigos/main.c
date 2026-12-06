/*
 * ============================================================================
 *  main.c - Mesa sísmica con protección - Zybo Z7 (Zynq-7000)
 * ============================================================================
 *
 *  RESUMEN
 *  -------
 *  Una cama sobre una mesa sísmica. Si el sismo llega a nivel 3 o más y el
 *  ultrasonido detecta a una persona, el programa cierra dos servos y una
 *  cúpula (motores DC) para protegerla. Todo el hardware se maneja leyendo y
 *  escribiendo directamente los registros de los periféricos AXI.
 *
 *  Nivel del sismo (1..5): lo calcula el ACELERÓMETRO (MPU6050). Cada medio
 *  segundo se toma el pico de aceleración horizontal y se compara con
 *  UMBRAL_NIVEL[] (cm/s²).
 *
 *  Botones EXTERNOS (Pmod JC, la FPGA queda dentro de la cama):
 *    JC1 ABRIR  -> servos y cúpula vuelven a su posición original
 *    JC2 PRUEBA -> ciclo de prueba: cierra, espera 1 s y abre de nuevo
 *    JC3 RESET  -> quita el bloqueo de la galga (solo si ya no hay peso)
 *                  y vuelve a calibrar el acelerómetro (mesa quieta)
 *
 *  Protección:
 *    Con nivel NIVEL_ALERTA (3) o más y el ultrasonido detectando a alguien,
 *    se cierra todo (servos + cúpula). Queda cerrado hasta presionar ABRIR.
 *    Después de abrir, no se vuelve a cerrar hasta que la persona se retire.
 *
 *  Galga (ADC, Pmod JA1/JA7):
 *    Si detecta peso con la cúpula cerrada (o cerrándose), BLOQUEA la
 *    apertura: ABRIR y PRUEBA no hacen nada. El bloqueo se queda aunque el
 *    peso desaparezca, hasta que alguien presione RESET sin peso encima.
 *
 *  Display TM1637:  [nivel][aceleración]   ej. "3125" = nivel 3, 125 cm/s²
 *    "----" parpadeando = bloqueado por la galga
 *    "E---"             = el acelerómetro no responde (RESET lo reintenta)
 *
 *  LEDs:  barra con el nivel (nivel 1 = apagados, nivel 5 = los 4).
 *         Mientras el ultrasonido detecta a alguien, los 4 LEDs parpadean.
 *
 *  Mapa de periféricos (CONFIRMEN las direcciones en el Address Editor):
 *    axi_gpio_0   0x4120_0000  canal 1 = 4 LEDs   canal 2 = 3 botones externos (JC)
 *    axi_gpio_1   0x4121_0000  canal 1 = motores (4 bits al puente H)
 *    axi_gpio_2   0x4122_0000  MPU6050 (SCL/SDA)          -> mpu6050.h
 *    axi_gpio_3   0x4123_0000  canal 1 = display (32 bits) canal 2 = ultrasonido
 *    axi_timer_0  0x4280_0000  servo 1 (JE1)
 *    axi_timer_1  0x4281_0000  servo 2 (JE2)
 *    xadc_wiz_0   0x43C0_0000  galga (VAUX14)              -> adc.h
 *
 *  ORGANIZACIÓN DEL ARCHIVO
 *  ------------------------
 *    1. Constantes de configuración (lo que se calibra)
 *    2. Servos       : PWM con AXI Timer, movimiento gradual
 *    3. Cúpula       : motores DC que giran un tiempo fijo y frenan
 *    4. Display      : arma los 4 dígitos para display_tm1637_4d.v
 *    5. Niveles/LEDs : aceleración -> nivel, nivel -> barra de LEDs
 *    6. Estados      : ABIERTO / CERRANDO / CERRADO / ABRIENDO
 *    7. main()       : inicialización + lazo infinito de ~1 ms por vuelta
 *
 *  IDEA CLAVE: nada en el lazo se queda esperando. Los movimientos se
 *  piden (cerrar(), abrir()) y luego avanzan un poquito en cada vuelta,
 *  así el programa sigue leyendo botones y sensores mientras algo se mueve.
 * ============================================================================
 */

#include <stdint.h>
#include "sleep.h"          /* usleep(), viene con el BSP standalone de Vitis */
#include "xil_printf.h"     /* xil_printf(): printf liviano por la UART       */
#include "adc.h"            /* galga: adc_actualizar(), adc_alerta()        */
#include "mpu6050.h"        /* acelerómetro: mpu_iniciar(), mpu_leer_cms2() */

/* ======================================================================== */
/*  1. CONSTANTES DE CONFIGURACIÓN                                          */
/* ======================================================================== */

/* ---------- Direcciones base ---------- */
#define GPIO0_BASE    0x41200000u   /* LEDs + botones          */
#define GPIO1_BASE    0x41210000u   /* puente H de la cúpula   */
#define GPIO3_BASE    0x41230000u   /* display + ultrasonido   */
#define TIMER0_BASE   0x42800000u   /* servo 1                 */
#define TIMER1_BASE   0x42810000u   /* servo 2                 */

/* Acceso directo a un registro de 32 bits del hardware.
 * "volatile" obliga a leer/escribir el hardware cada vez (ver adc.c). */
#define REG(base, off)  (*(volatile uint32_t *)(uintptr_t)((base) + (off)))

/* Registros usados. En un AXI GPIO el canal 1 está en 0x00 y el canal 2 en 0x08. */
#define LED_REG       REG(GPIO0_BASE, 0x00)   /* GPIO_DATA  canal 1 */
#define BUTTON_REG    REG(GPIO0_BASE, 0x08)   /* GPIO2_DATA canal 2 */
#define MOTOR_REG     REG(GPIO1_BASE, 0x00)   /* 4 bits IN1..IN4 del puente H */
#define DISPLAY_REG   REG(GPIO3_BASE, 0x00)   /* 32 bits hacia display_tm1637_4d.v */
#define US_REG        REG(GPIO3_BASE, 0x08)   /* bit 0 = "objeto" de US.v */

/* ---------- Botones externos (Pmod JC) ---------- */
#define BTN_ABRIR     (1u << 0)     /* JC1 */
#define BTN_PRUEBA    (1u << 1)     /* JC2 */
#define BTN_RESET     (1u << 2)     /* JC3 */
#define BTN_MASCARA   0x7u          /* los 3 bits de botones */

/* ---------- Niveles ---------- */
#define NIVEL_MIN     1u
#define NIVEL_MAX     5u
#define NIVEL_ALERTA  3u            /* desde este nivel se activa la protección */

/* Aceleración mínima (cm/s²) para cada nivel; por debajo de UMBRAL_NIVEL[2]
 * es nivel 1. Valores aproximados a la escala de Mercalli (V, VI, VII, VIII).
 * CALÍBRENLOS sacudiendo la mesa: miren qué marca el display en cada caso.
 * El índice del arreglo es el nivel: UMBRAL_NIVEL[3] = 90 -> nivel 3 desde
 * 90 cm/s². Los índices 0 y 1 no se usan. */
static const uint32_t UMBRAL_NIVEL[NIVEL_MAX + 1] = { 0, 0, 38, 90, 177, 333 };

/* ---------- Acelerómetro ---------- */
#define ACEL_MS           50u       /* una lectura cada ~50 ms                 */
#define LECTURAS_VENTANA  10u       /* pico de 10 lecturas (~0,5 s) = un nivel */
#define ACEL_MAX_FALLAS   5u        /* lecturas fallidas seguidas -> error      */
#define VER_LECTURAS      1         /* 1 = imprime cada ventana por la UART    */

/* ---------- Galga ----------
 * 0 = probar SIN galga: no se lee el XADC y nunca hay bloqueo por peso.
 *     (Úsenlo también si el XADC todavía no está en el diseño de Vivado.)
 *     adc.c debe seguir en el proyecto: el printf usa adc_mV().
 * 1 = funcionamiento normal con la galga en JA1/JA7. */
#define USAR_GALGA        1

/* ---------- Cúpula: motores amarillos en el puente H ----------
 * Bits: 0 = IN1, 1 = IN2, 2 = IN3, 3 = IN4.
 * IN1/IN2 mueven un lado del puente y IN3/IN4 el otro.
 * Si la cúpula se cierra hacia el lado contrario, intercambien CERRAR y ABRIR. */
#define CUPULA_CERRAR   0x5u        /* IN1 = 1, IN3 = 1  (0101) */
#define CUPULA_ABRIR    0xAu        /* IN2 = 1, IN4 = 1  (1010) */
#define CUPULA_FRENO    0xFu        /* las dos entradas en 1: frena en seco */
#define CUPULA_PARADA   0x0u        /* todo en 0: motores libres */

/* Tiempo que deben girar los motores para dar 90 grados. HAY QUE CALIBRARLO:
 * si giran de más, bájenlo; si se quedan cortos, súbanlo.
 * Se cuenta en vueltas del lazo (~1 ms cada una), no en ms exactos. */
#define T_CUPULA_MS   200u
#define T_FRENO_MS    100u          /* freno al final para que no sigan por inercia */

/* ---------- Servos ----------
 * Si uno gira hacia el lado contrario, intercambien sus dos valores.
 * Si en reposo queda un poco inclinado, corrijan aquí (por ejemplo 3 en vez de 0). */
#define SERVO1_ABIERTO   0u
#define SERVO1_CERRADO   180u
#define SERVO2_ABIERTO   180u       /* servo 2 gira al revés que el 1 */
#define SERVO2_CERRADO   0u
#define SERVO_PASO       180u       /* 180 = van directo, a la velocidad máxima del servo.
                                       Con 6 se mueven en ~0,3 s, con 2 en ~0,9 s */
#define SERVO_PASO_MS    10u        /* cada cuánto avanzan un paso */

#define CLK_HZ        50000000u     /* FCLK_CLK0 */
#define PERIOD_US     20000u        /* 20 ms -> 50 Hz */
#define PULSE_MIN_US  500u          /* pulso para 0 grados   (SG90/MG90: 500)  */
#define PULSE_MAX_US  2500u         /* pulso para 180 grados (SG90/MG90: 2500) */

/* ---------- Tiempos del lazo principal (una vuelta por ms) ---------- */
#define BOTONES_MS        20u       /* lectura de botones y ultrasonido   */
#define PARPADEO_MS       250u      /* parpadeo de LEDs y refresco del display */
#define T_PRUEBA_PAUSA_MS 1000u     /* en la prueba: tiempo cerrado antes de abrir */

/* Códigos especiales de dígito que entiende display_tm1637_4d.v
 * (0-9 = número, A = '-', E = 'E', cualquier otro = apagado). */
#define DIG_GUION     0xAu
#define DIG_E         0xEu
#define DIG_APAGADO   0xFu

/* ======================================================================== */
/*  2. SERVOS (AXI Timer en modo PWM)                                       */
/*                                                                          */
/*  Cada servo usa un AXI Timer: el contador 0 fija el período (20 ms) y   */
/*  el contador 1 el ancho del pulso (500..2500 us = 0..180 grados).       */
/* ======================================================================== */

/* Registros del AXI Timer (manual PG079) */
#define TCSR0(b)  REG(b, 0x00)      /* control contador 0          */
#define TLR0(b)   REG(b, 0x04)      /* carga contador 0 = período  */
#define TCSR1(b)  REG(b, 0x10)      /* control contador 1          */
#define TLR1(b)   REG(b, 0x14)      /* carga contador 1 = pulso    */

/* Bits del registro de control TCSR */
#define TCSR_UDT   (1u << 1)        /* cuenta hacia abajo               */
#define TCSR_GENT  (1u << 2)        /* habilita la salida del contador  */
#define TCSR_ARHT  (1u << 4)        /* auto-recarga                     */
#define TCSR_LOAD  (1u << 5)        /* copia TLR al contador            */
#define TCSR_ENT   (1u << 7)        /* enciende el contador             */
#define TCSR_PWMA  (1u << 9)        /* modo PWM                         */

/* Microsegundos -> ciclos de reloj (50 ciclos por us a 50 MHz) */
#define US_TO_TICKS(us)  ((CLK_HZ / 1000000u) * (us))

/* Pone el servo del timer 'base' en 'grados' (0..180) de inmediato.
 * Regla de tres: us = 500 + 2000 * grados / 180. El "- 2" es la corrección
 * de 2 ciclos que pide el manual del AXI Timer. */
static void servo_angulo(uint32_t base, uint32_t grados)
{
    uint32_t us;

    if (grados > 180u) {
        grados = 180u;
    }
    us = PULSE_MIN_US + ((PULSE_MAX_US - PULSE_MIN_US) * grados) / 180u;
    TLR1(base) = US_TO_TICKS(us) - 2u;
}

/* Configura el timer en PWM y deja el servo en 'grados'.
 * Orden: detener, cargar valores, LOAD, configurar modo, encender. */
static void servo_init(uint32_t base, uint32_t grados)
{
    const uint32_t cfg = TCSR_UDT | TCSR_GENT | TCSR_ARHT | TCSR_PWMA;

    TCSR0(base) = 0;                            /* detener los dos contadores */
    TCSR1(base) = 0;
    TLR0(base)  = US_TO_TICKS(PERIOD_US) - 2u;  /* período de 20 ms           */
    servo_angulo(base, grados);                 /* ancho de pulso inicial     */
    TCSR0(base) = TCSR_LOAD;                    /* cargar TLR en los contadores */
    TCSR1(base) = TCSR_LOAD;
    TCSR0(base) = cfg;                          /* modo PWM, aún apagados     */
    TCSR1(base) = cfg;
    TCSR0(base) = cfg | TCSR_ENT;               /* encender: sale la señal    */
    TCSR1(base) = cfg | TCSR_ENT;
}

/* Los servos se mueven poco a poco hacia su objetivo (más suave y sin
 * picos grandes de corriente). */
static const uint32_t SERVO_BASE[2] = { TIMER0_BASE, TIMER1_BASE };
static uint32_t servo_pos[2] = { SERVO1_ABIERTO, SERVO2_ABIERTO };  /* dónde está cada uno  */
static uint32_t servo_obj[2] = { SERVO1_ABIERTO, SERVO2_ABIERTO };  /* a dónde debe llegar  */

/* Fija el objetivo de los dos servos. No los mueve: eso lo hace servos_paso(). */
static void servos_objetivo(uint32_t a1, uint32_t a2)
{
    servo_obj[0] = a1;
    servo_obj[1] = a2;
}

/* Llamar cada SERVO_PASO_MS. Devuelve 1 cuando los dos llegaron.
 * Acerca cada servo a su objetivo como máximo SERVO_PASO grados; si le
 * falta menos que eso, salta directo al objetivo. Solo escribe el timer
 * cuando la posición cambió. */
static uint32_t servos_paso(void)
{
    uint32_t i, listos = 1;

    for (i = 0; i < 2u; i++) {
        uint32_t p = servo_pos[i], o = servo_obj[i];

        if (p < o) {                                /* tiene que subir */
            p = (o - p > SERVO_PASO) ? p + SERVO_PASO : o;
        } else if (p > o) {                         /* tiene que bajar */
            p = (p - o > SERVO_PASO) ? p - SERVO_PASO : o;
        }
        if (p != servo_pos[i]) {
            servo_pos[i] = p;
            servo_angulo(SERVO_BASE[i], p);
        }
        if (p != o) {
            listos = 0;                             /* este todavía no llegó */
        }
    }
    return listos;
}

/* ======================================================================== */
/*  3. CÚPULA (motores amarillos): giran un tiempo fijo y luego frenan      */
/*                                                                          */
/*  No hay sensor de posición: la cúpula se controla por tiempo.            */
/*  Secuencia de un movimiento: girar 'ms' vueltas -> frenar T_FRENO_MS     */
/*  vueltas -> parar.                                                       */
/* ======================================================================== */
static uint32_t cupula_sentido  = CUPULA_PARADA;   /* patrón que se escribe al puente H */
static uint32_t cupula_restante = 0;    /* ms de giro que faltan */
static uint32_t cupula_freno    = 0;    /* ms de freno que faltan */

/* Ordena un movimiento: sentido (CUPULA_CERRAR / CUPULA_ABRIR) y duración. */
static void cupula_mover(uint32_t sentido, uint32_t ms)
{
    cupula_sentido  = sentido;
    cupula_restante = ms;
    cupula_freno    = T_FRENO_MS;
}

/* Llamar cada 1 ms. Devuelve 1 cuando terminó el movimiento. */
static uint32_t cupula_paso(void)
{
    if (cupula_restante > 0u) {         /* fase 1: girando */
        MOTOR_REG = cupula_sentido;
        cupula_restante--;
        return 0;
    }
    if (cupula_freno > 0u) {            /* fase 2: frenando */
        MOTOR_REG = CUPULA_FRENO;
        cupula_freno--;
        return 0;
    }
    MOTOR_REG = CUPULA_PARADA;          /* fase 3: quieta */
    return 1;
}

/* ======================================================================== */
/*  4. DISPLAY                                                              */
/*                                                                          */
/*  DISPLAY_REG lleva 4 dígitos de 4 bits cada uno:                         */
/*     bits 15..12 = dígito 1 (izquierda) ... bits 3..0 = dígito 4          */
/*  display_tm1637_4d.v los toma de ahí y los envía al TM1637.              */
/* ======================================================================== */

/* Muestra el nivel en el primer dígito y la aceleración en los otros tres. */
static void display_mostrar(uint32_t nivel, uint32_t acel)
{
    uint32_t c, d, u;

    if (acel > 999u) {                  /* solo caben 3 dígitos */
        acel = 999u;
    }
    c = acel / 100u;                    /* centenas */
    d = (acel / 10u) % 10u;             /* decenas  */
    u = acel % 10u;                     /* unidades */

    if (c == 0u) {                  /* apaga ceros a la izquierda: "3 45" */
        c = DIG_APAGADO;
        if (d == 0u) {
            d = DIG_APAGADO;
        }
    }
    DISPLAY_REG = (nivel << 12) | (c << 8) | (d << 4) | u;
}

/* Escribe 4 códigos sueltos (para mensajes como "----" o "E---"). */
static void display_codigo(uint32_t d1, uint32_t d2, uint32_t d3, uint32_t d4)
{
    DISPLAY_REG = (d1 << 12) | (d2 << 8) | (d3 << 4) | d4;
}

/* ======================================================================== */
/*  5. NIVELES Y LEDS                                                       */
/* ======================================================================== */

/* Convierte aceleración (cm/s²) en nivel 1..5: se queda con el nivel más
 * alto cuyo umbral se alcanza. */
static uint32_t nivel_de(uint32_t acel)        /* cm/s² -> nivel 1..5 */
{
    uint32_t n, nivel = NIVEL_MIN;

    for (n = NIVEL_MIN + 1u; n <= NIVEL_MAX; n++) {
        if (acel >= UMBRAL_NIVEL[n]) {
            nivel = n;
        }
    }
    return nivel;
}

/* Barra de LEDs: (1 << (nivel-1)) - 1 da tantos unos como (nivel - 1). */
static uint32_t leds_nivel(uint32_t nivel)     /* 1 -> 0000, 2 -> 0001 ... 5 -> 1111 */
{
    return (1u << (nivel - 1u)) - 1u;
}

/* ======================================================================== */
/*  6. ESTADOS DE LA CAMA                                                   */
/*                                                                          */
/*     ABIERTO --(alerta o PRUEBA)--> CERRANDO --(terminó)--> CERRADO       */
/*        ^                              |                       |          */
/*        |                        (ABRIR a mitad)         (ABRIR o fin     */
/*        |                              v                  de PRUEBA)      */
/*        +---------(terminó)------- ABRIENDO <------------------+          */
/* ======================================================================== */
enum { ABIERTO, CERRANDO, CERRADO, ABRIENDO };

static uint32_t estado = ABIERTO;

/* Empieza a cerrar: servos a la posición cerrada y cúpula girando. */
static void cerrar(void)
{
    estado = CERRANDO;
    servos_objetivo(SERVO1_CERRADO, SERVO2_CERRADO);
    cupula_mover(CUPULA_CERRAR, T_CUPULA_MS);
}

/* Empieza a abrir.
 * También sirve a mitad del cierre: la cúpula regresa solo lo que alcanzó a girar */
static void abrir(void)
{
    uint32_t girado = T_CUPULA_MS;      /* si estaba CERRADO giró todo */

    if (estado == CERRANDO) {
        girado = T_CUPULA_MS - cupula_restante;   /* lo que alcanzó a girar */
    }
    estado = ABRIENDO;
    servos_objetivo(SERVO1_ABIERTO, SERVO2_ABIERTO);
    cupula_mover(CUPULA_ABRIR, girado);
}

/* Inicia y calibra el acelerómetro. La mesa debe estar quieta (~0,5 s).
 * Devuelve 1 si el sensor respondió, 0 si no. */
static uint32_t acelerometro_preparar(void)
{
    if (mpu_iniciar() && mpu_calibrar()) {
        xil_printf("Acelerometro listo y calibrado\r\n");
        return 1;
    }
    xil_printf("ERROR: el acelerometro no responde\r\n");
    return 0;
}

/* ======================================================================== */
/*  7. PROGRAMA PRINCIPAL                                                   */
/* ======================================================================== */
int main(void)
{
    /* ---- Variables del lazo ---- */
    uint32_t nivel     = NIVEL_MIN;
    uint32_t acel_vent = 0;      /* pico de la última ventana (lo que se muestra) */
    uint32_t pico      = 0;      /* pico de la ventana en curso */
    uint32_t n_lect    = 0;      /* lecturas hechas en la ventana en curso */
    uint32_t fallas    = 0;      /* lecturas fallidas seguidas del acelerómetro */
    uint32_t mpu_ok;             /* 1 = el acelerómetro funciona */
    uint32_t prev      = BUTTON_REG & BTN_MASCARA;  /* botones en la lectura anterior */
    uint32_t armado    = 1;      /* 0 = espera a que la persona se retire */
    uint32_t objeto    = 0;      /* 1 = el ultrasonido detecta a alguien */
    uint32_t peso      = 0;      /* galga: hay peso ahora mismo */
    uint32_t bloqueado = 0;      /* galga: bloqueo guardado hasta RESET */
    uint32_t prueba    = 0;      /* 1 = el movimiento actual es el de PRUEBA */
    uint32_t t_prueba  = 0;      /* ms que lleva cerrado en la prueba */
    uint32_t cup_listo = 1, srv_listo = 1;   /* 1 = cúpula / servos terminaron */
    /* Contadores de cada tarea periódica (se incrementan una vez por vuelta) */
    uint32_t t_btn = 0, t_led = 0, t_srv = 0, t_acel = 0;
    uint32_t parpadeo = 0;       /* alterna 0/1 cada 250 ms */

    /* ---- Inicialización: todo en posición abierta y quieto ---- */
    MOTOR_REG = CUPULA_PARADA;
    servo_init(TIMER0_BASE, SERVO1_ABIERTO);
    servo_init(TIMER1_BASE, SERVO2_ABIERTO);
    LED_REG = leds_nivel(nivel);
    display_codigo(DIG_GUION, DIG_GUION, DIG_GUION, DIG_GUION);

    xil_printf("\r\nMesa sismica - iniciando\r\n");
    mpu_ok = acelerometro_preparar();

    /* ---- Lazo infinito: cada vuelta dura ~1 ms (usleep al final) ---- */
    while (1)
    {
        /* ---- Movimientos (cada 1 ms la cúpula, cada 10 ms los servos) ---- */
        cup_listo = cupula_paso();
        if (++t_srv >= SERVO_PASO_MS) {
            t_srv     = 0;
            srv_listo = servos_paso();
        }

        /* ---- ¿Terminó el movimiento? Cambia de estado ---- */
        if (estado == CERRANDO && cup_listo && srv_listo) {
            estado   = CERRADO;
            t_prueba = 0;                        /* empieza a contar la pausa de prueba */
            xil_printf("Cerrado\r\n");
        }
        if (estado == ABRIENDO && cup_listo && srv_listo) {
            estado = ABIERTO;
            if (!prueba) {
                armado = 0;                      /* no cerrar con la persona aún ahí */
            }
            prueba = 0;
            xil_printf("Abierto\r\n");
        }

        /* ---- Galga: con la cama cerrada, el peso bloquea la apertura ---- */
#if USAR_GALGA
        adc_actualizar();
        peso = adc_alerta();
#endif
        /* Nota: "estado != ABIERTO" incluye también ABRIENDO */
        if (peso && estado != ABIERTO && !bloqueado) {
            bloqueado = 1;
            prueba    = 0;                       /* la prueba ya no se reabre sola */
            xil_printf("BLOQUEADO: la galga detecta peso (%d mV)\r\n", (int)adc_mV());
        }

        /* ---- Prueba: cerrado un momento y vuelve a abrir ---- */
        if (prueba && estado == CERRADO && ++t_prueba >= T_PRUEBA_PAUSA_MS) {
            xil_printf("Prueba: abriendo\r\n");
            abrir();
        }

        /* ---- Acelerómetro (no se lee mientras la cúpula se mueve: la
         *      lectura tarda unos ms y alargaría el giro de los motores) ---- */
        if (++t_acel >= ACEL_MS && estado != CERRANDO && estado != ABRIENDO) {
            uint32_t a;

            t_acel = 0;
            if (mpu_ok) {
                if (mpu_leer_cms2(&a)) {
                    fallas = 0;
                    if (a > pico) {              /* guarda el pico de la ventana */
                        pico = a;
                    }
                    if (++n_lect >= LECTURAS_VENTANA) {
                        /* Ventana completa (~0,5 s): el pico define el nivel */
                        acel_vent = pico;
                        nivel     = nivel_de(pico);
                        pico      = 0;
                        n_lect    = 0;
#if VER_LECTURAS
                        xil_printf("acel %3d cm/s2  nivel %d  persona %d  galga %4d mV\r\n",
                                   (int)acel_vent, (int)nivel, (int)objeto,
                                   USAR_GALGA ? (int)adc_mV() : 0);
#endif
                    }
                } else if (++fallas >= ACEL_MAX_FALLAS) {
                    /* Muchas fallas seguidas: se da el sensor por perdido.
                     * Con nivel 1 fijo la protección automática queda inactiva. */
                    mpu_ok = 0;
                    nivel  = NIVEL_MIN;
                    xil_printf("ERROR: se perdio el acelerometro\r\n");
                }
            }
        }

        /* ---- Botones y ultrasonido (cada 20 ms) ----
         * Leer cada 20 ms sirve también de antirrebote para los botones. */
        if (++t_btn >= BOTONES_MS) {
            uint32_t ahora    = BUTTON_REG & BTN_MASCARA;
            uint32_t pulsados = ahora & ~prev;   /* flanco de subida: recién presionado */
            /* nivel para la alarma: el de la última ventana o el pico que va
             * en la actual, así reacciona sin esperar a que termine la ventana */
            uint32_t n_alarma = nivel;

            if (nivel_de(pico) > n_alarma) {
                n_alarma = nivel_de(pico);
            }

            t_btn = 0;
            prev  = ahora;

            /* Ultrasonido: US.v pone el bit 0 en 1 si hay algo a <= 7 cm
             * durante 0,5 s seguidos */
            objeto = US_REG & 0x1u;
            if (!objeto) {
                armado = 1;                      /* la persona se retiró */
                LED_REG = leds_nivel(nivel);
            }

            /* Sismo de verdad durante una prueba: ya no se reabre sola */
            if (prueba && objeto && n_alarma >= NIVEL_ALERTA) {
                prueba = 0;
            }

            /* Cerrar: nivel de alerta + alguien detectado */
            if (estado == ABIERTO && armado && objeto && n_alarma >= NIVEL_ALERTA) {
                xil_printf("ALERTA: nivel %d con persona -> cerrando\r\n", (int)n_alarma);
                cerrar();
            }

            /* ABRIR: con la cama cerrada o cerrándose, si la galga lo permite */
            if ((pulsados & BTN_ABRIR) && (estado == CERRADO || estado == CERRANDO)) {
                if (bloqueado || peso) {
                    xil_printf("ABRIR ignorado: bloqueado por la galga\r\n");
                } else {
                    xil_printf("Abriendo\r\n");
                    prueba = 0;
                    abrir();
                }
            }

            /* PRUEBA: solo con la cama abierta y sin bloqueo */
            if ((pulsados & BTN_PRUEBA) && estado == ABIERTO) {
                if (bloqueado) {
                    xil_printf("PRUEBA ignorada: bloqueado por la galga\r\n");
                } else {
                    xil_printf("Prueba: cerrando\r\n");
                    prueba = 1;
                    cerrar();
                }
            }

            /* RESET: quita el bloqueo (sin peso) y recalibra el acelerómetro.
             * Solo con la cama quieta (ABIERTO o CERRADO). La recalibración
             * detiene el lazo un momento (32 lecturas I2C). */
            if ((pulsados & BTN_RESET) && (estado == ABIERTO || estado == CERRADO)) {
                if (peso) {
                    xil_printf("RESET: todavia hay peso, el bloqueo sigue\r\n");
                } else {
                    if (bloqueado) {
                        xil_printf("RESET: bloqueo quitado\r\n");
                    }
                    bloqueado = 0;
                }
                MOTOR_REG = CUPULA_PARADA;
                mpu_ok = acelerometro_preparar();
                pico   = 0;                      /* empieza una ventana nueva */
                n_lect = 0;
                fallas = 0;
                nivel  = NIVEL_MIN;
                prev   = BUTTON_REG & BTN_MASCARA;  /* evita detectar pulsaciones viejas */
            }
        }

        /* ---- LEDs y display (cada 250 ms) ---- */
        if (++t_led >= PARPADEO_MS) {
            t_led    = 0;
            parpadeo = !parpadeo;
            if (objeto) {                        /* persona detectada: LEDs parpadean */
                LED_REG = parpadeo ? 0xFu : 0x0u;
            }

            /* Prioridad del display: error > bloqueo > nivel y aceleración */
            if (!mpu_ok) {
                display_codigo(DIG_E, DIG_GUION, DIG_GUION, DIG_GUION);
            } else if (bloqueado && parpadeo) {
                display_codigo(DIG_GUION, DIG_GUION, DIG_GUION, DIG_GUION);
            } else {
                display_mostrar(nivel, acel_vent);
            }
        }

        usleep(1000);                            /* ~1 ms por vuelta del lazo */
    }

    return 0;                                    /* nunca se llega aquí */
}