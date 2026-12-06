/*
 * ============================================================================
 *  mpu6050.c - I2C por software + lectura del MPU6050
 * ============================================================================
 *  El archivo está organizado en capas, de la más baja a la más alta:
 *
 *    1. Pines         : soltar / bajar SCL y SDA, leer SDA
 *    2. Protocolo I2C : START, STOP, escribir un byte, leer un byte
 *    3. Registros     : escribir / leer registros del MPU6050
 *    4. Funciones públicas (las de mpu6050.h): iniciar, calibrar, leer
 *
 *  Cada capa solo usa la de abajo, así que para entender una función basta
 *  con saber qué hacen las de la capa anterior.
 * ============================================================================
 */
#include "mpu6050.h"

/* Acceso directo a un registro de 32 bits (ver explicación en adc.c). */
#define REG(base, off)  (*(volatile uint32_t *)(uintptr_t)((base) + (off)))

/* Registros del AXI GPIO (manual PG144), canal 1:
 *   GPIO_DATA (0x00): al escribir fija el valor de los pines que son salida;
 *                     al leer devuelve el valor real de los pines.
 *   GPIO_TRI  (0x04): dirección de cada pin. 1 = entrada (pin suelto, en
 *                     alta impedancia), 0 = salida.                        */
#define I2C_DATA        REG(MPU_GPIO_BASE, 0x00)   /* GPIO_DATA */
#define I2C_TRI         REG(MPU_GPIO_BASE, 0x04)   /* GPIO_TRI: 1 = entrada (suelto) */

/* Máscaras de bit de cada pin dentro del GPIO */
#define SCL             0x01u       /* bit 0 -> JE3 */
#define SDA             0x02u       /* bit 1 -> JE4 */

/* Dirección I2C de 7 bits del MPU6050 (pin AD0 del módulo a tierra).
 * Si AD0 está a 3,3 V la dirección sería 0x69. */
#define MPU6050_ADDR    0x68u

#define CAL_MUESTRAS    32          /* lecturas promediadas para el cero */

/* Copias en memoria de lo último que se escribió en GPIO_DATA y GPIO_TRI.
 * Se usan para cambiar UN pin sin alterar el otro: se modifica el bit en
 * la copia y se escribe la copia completa al registro.
 * Arrancan en 0x03 = los dos pines sueltos (en reposo el bus I2C está en 1). */
static uint32_t gpio_latch = 0x03u;
static uint32_t gpio_dir   = 0x03u;

/* "Cero" de cada eje en mg, calculado por mpu_calibrar().
 * Incluye la parte de la gravedad que cae en X o Y si el sensor está inclinado. */
static int32_t  cero_x = 0, cero_y = 0;

/* ======================================================================== */
/*  CAPA 1 - Pines SCL / SDA                                                */
/*                                                                          */
/*  En I2C ningún dispositivo pone un 1 "a la fuerza": un pin se pone en 0  */
/*  o se SUELTA, y la resistencia pull-up lo sube a 1. Así, si dos          */
/*  dispositivos hablan a la vez, nadie hace corto. Aquí se imita con el    */
/*  registro TRI: "soltar" = pin como entrada; "bajo" = pin como salida en 0.*/
/* ======================================================================== */

/* Espera un rato fijo. Define la velocidad del reloj I2C.
 * "volatile" impide que el compilador elimine el lazo por "no hacer nada". */
static void i2c_retardo(void)
{
    volatile int i;
    for (i = 0; i < I2C_RETARDO; i++);
}

/* Suelta el pin: la pull-up lo lleva a 1. */
static void pin_soltar(uint32_t pin)
{
    gpio_latch |= pin;          /* dato = 1 (no importa mucho: va a ser entrada) */
    I2C_DATA = gpio_latch;
    gpio_dir |= pin;            /* TRI = 1 -> pin como entrada (suelto)          */
    I2C_TRI = gpio_dir;
}

/* Pone el pin en 0. */
static void pin_bajo(uint32_t pin)
{
    gpio_latch &= ~pin;         /* dato = 0 primero, para que al volverse salida */
    I2C_DATA = gpio_latch;      /* salga directamente en 0 (sin un pico en 1)    */
    gpio_dir &= ~pin;           /* TRI = 0 -> pin como salida                    */
    I2C_TRI = gpio_dir;
}

/* Lee el valor real de la línea SDA: devuelve 1 o 0. */
static int sda_leer(void)
{
    return (I2C_DATA & SDA) ? 1 : 0;
}

/* ======================================================================== */
/*  CAPA 2 - Protocolo I2C (igual al código de prueba)                      */
/*                                                                          */
/*  Regla del I2C: SDA solo puede cambiar mientras SCL está en 0. Si SDA    */
/*  cambia con SCL en 1, es una señal especial: START (SDA baja) o STOP     */
/*  (SDA sube).                                                             */
/* ======================================================================== */

/* Condición de START: con SCL en 1, SDA pasa de 1 a 0.
 * Avisa a todos los dispositivos del bus que empieza una transmisión.
 * Termina con SCL en 0, listo para enviar el primer bit. */
static void i2c_start(void)
{
    pin_soltar(SDA); i2c_retardo();   /* SDA = 1                          */
    pin_soltar(SCL); i2c_retardo();   /* SCL = 1                          */
    pin_bajo(SDA);   i2c_retardo();   /* SDA 1 -> 0 con SCL en 1 = START  */
    pin_bajo(SCL);   i2c_retardo();   /* SCL = 0                          */
}

/* Condición de STOP: con SCL en 1, SDA pasa de 0 a 1.
 * Termina la transmisión y deja el bus libre (los dos pines en 1). */
static void i2c_stop(void)
{
    pin_bajo(SDA);   i2c_retardo();   /* SDA = 0                          */
    pin_soltar(SCL); i2c_retardo();   /* SCL = 1                          */
    pin_soltar(SDA); i2c_retardo();   /* SDA 0 -> 1 con SCL en 1 = STOP   */
}

/* Envía un byte, bit más significativo primero, y lee el ACK.
 * Devuelve 1 si el sensor respondió ACK (recibió el byte), 0 si no. */
static int i2c_escribir(uint8_t dato)          /* devuelve 1 si hubo ACK */
{
    int i, ack;

    for (i = 0; i < 8; i++) {
        /* Pone el bit 7 en SDA (con SCL en 0) */
        if (dato & 0x80u) pin_soltar(SDA);
        else              pin_bajo(SDA);
        i2c_retardo();
        pin_soltar(SCL); i2c_retardo();   /* pulso de reloj: el sensor lee el bit */
        pin_bajo(SCL);   i2c_retardo();
        dato <<= 1;                        /* el siguiente bit pasa a la posición 7 */
    }
    /* Noveno pulso = ACK: se suelta SDA y el sensor la pone en 0 si recibió bien */
    pin_soltar(SDA); i2c_retardo();
    pin_soltar(SCL); i2c_retardo();
    ack = sda_leer();                      /* 0 = ACK (recibido), 1 = NACK      */
    pin_bajo(SCL);   i2c_retardo();

    return (ack == 0);
}

/* Recibe un byte del sensor, bit más significativo primero.
 * ack = 1 -> al final responde ACK  (le pide al sensor el siguiente byte)
 * ack = 0 -> al final responde NACK (le dice que es el último byte)      */
static uint8_t i2c_leer(int ack)               /* ack = 1 si vienen más bytes */
{
    uint8_t dato = 0;
    int i;

    pin_soltar(SDA);                       /* SDA libre: ahora la controla el sensor */
    for (i = 0; i < 8; i++) {
        dato <<= 1;                        /* deja lugar para el bit nuevo           */
        pin_soltar(SCL); i2c_retardo();    /* SCL = 1: el bit es válido              */
        if (sda_leer()) dato |= 1u;        /* lo guarda en el bit 0                  */
        pin_bajo(SCL);   i2c_retardo();    /* SCL = 0: el sensor pone el siguiente   */
    }
    /* Noveno pulso: el procesador responde ACK (SDA = 0) o NACK (SDA = 1) */
    if (ack) pin_bajo(SDA);
    else     pin_soltar(SDA);
    i2c_retardo();
    pin_soltar(SCL); i2c_retardo();
    pin_bajo(SCL);
    pin_soltar(SDA);                       /* deja SDA libre otra vez                */

    return dato;
}

/* ======================================================================== */
/*  CAPA 3 - Registros del MPU6050                                          */
/*                                                                          */
/*  El primer byte de cada transmisión es la dirección del dispositivo      */
/*  (7 bits) corrida a la izquierda, con el bit 0 indicando la operación:  */
/*     (0x68 << 1) | 0 = 0xD0 -> escribir                                   */
/*     (0x68 << 1) | 1 = 0xD1 -> leer                                       */
/* ======================================================================== */

/* Escribe 'valor' en el registro 'reg' del sensor.
 * Trama: START, dirección+W, número de registro, valor, STOP.
 * Devuelve 1 si los tres bytes recibieron ACK. */
static int mpu_escribir(uint8_t reg, uint8_t valor)
{
    int ok;

    i2c_start();
    /* Con && se deja de enviar en cuanto un byte no recibe ACK */
    ok = i2c_escribir(MPU6050_ADDR << 1) &&
         i2c_escribir(reg) &&
         i2c_escribir(valor);
    i2c_stop();
    return ok;
}

/* Lee 'n' registros seguidos empezando en 'reg' (el sensor auto-incrementa)
 * y los guarda en buf[0] ... buf[n-1]. Devuelve 1 si el sensor respondió.
 * Trama: START, dirección+W, reg, START repetido, dirección+R,
 *        n bytes (ACK en todos menos el último, NACK en el último), STOP. */
static int mpu_leer(uint8_t reg, uint8_t *buf, int n)
{
    int i;

    /* 1) Le dice al sensor desde qué registro se va a leer */
    i2c_start();
    if (!i2c_escribir(MPU6050_ADDR << 1) || !i2c_escribir(reg)) {
        i2c_stop();
        return 0;                               /* el sensor no respondió */
    }
    /* 2) Cambia a modo lectura sin soltar el bus */
    i2c_start();                                /* repeated start */
    if (!i2c_escribir((MPU6050_ADDR << 1) | 1u)) {
        i2c_stop();
        return 0;
    }
    /* 3) Recibe los bytes. (i < n - 1) vale 1 en todos menos el último. */
    for (i = 0; i < n; i++) {
        buf[i] = i2c_leer(i < n - 1);
    }
    i2c_stop();
    return 1;
}

/* ======================================================================== */
/*  CAPA 4 - Funciones públicas (declaradas en mpu6050.h)                   */
/* ======================================================================== */

/* Detecta y configura el sensor. Devuelve 1 si todo salió bien. */
int mpu_iniciar(void)
{
    uint8_t quien;

    /* Deja el bus en reposo: los dos pines sueltos (en 1) */
    gpio_latch = 0x03u;
    gpio_dir   = 0x03u;
    I2C_DATA = gpio_latch;
    I2C_TRI  = gpio_dir;

    /* WHO_AM_I (registro 0x75) siempre vale 0x68 en un MPU6050.
     * Si no responde o responde otra cosa, no hay sensor (o está mal conectado). */
    if (!mpu_leer(0x75, &quien, 1) || quien != 0x68u) {   /* WHO_AM_I */
        return 0;
    }
    /* Configuración. Si una escritura falla, && corta y devuelve 0. */
    return mpu_escribir(0x6B, 0x00) &&     /* PWR_MGMT_1: despertar (arranca dormido) */
           mpu_escribir(0x1A, 0x03) &&     /* CONFIG: filtro pasa-bajos 44 Hz         */
           mpu_escribir(0x1C, 0x00);       /* ACCEL_CONFIG: ±2 g (máxima resolución)  */
}

/* Lee la aceleración cruda de X e Y y la convierte a mg. */
int mpu_leer_xy_mg(int32_t *x_mg, int32_t *y_mg)
{
    uint8_t b[4];                  /* XH XL YH YL (registros 0x3B..0x3E) */
    int16_t x, y;

    if (!mpu_leer(0x3B, b, 4)) {
        return 0;
    }
    /* Cada eje es un entero de 16 bits con signo: byte alto primero.
     * Se unen los dos bytes y el cast a int16_t recupera el signo. */
    x = (int16_t)(((uint16_t)b[0] << 8) | b[1]);
    y = (int16_t)(((uint16_t)b[2] << 8) | b[3]);
    /* En ±2 g el sensor da 16384 cuentas por cada g -> mg = cuentas * 1000 / 16384.
     * Se pasa a int32_t antes de multiplicar para que no se desborde. */
    *x_mg = ((int32_t)x * 1000) / 16384;       /* ±2 g -> 16384 cuentas por g */
    *y_mg = ((int32_t)y * 1000) / 16384;
    return 1;
}

/* Promedia varias lecturas con la mesa quieta: ese es el "cero" de cada eje
 * (incluye la parte de la gravedad que cae en X e Y si el sensor está inclinado).
 * Después, mpu_leer_cms2() le resta este cero a cada lectura, así con la mesa
 * quieta la aceleración da ~0 aunque el sensor no esté perfectamente horizontal. */
int mpu_calibrar(void)
{
    int32_t x, y, sx = 0, sy = 0;
    int i;

    for (i = 0; i < CAL_MUESTRAS; i++) {
        if (!mpu_leer_xy_mg(&x, &y)) {
            return 0;                   /* el sensor dejó de responder */
        }
        sx += x;                        /* suma de todas las lecturas  */
        sy += y;
    }
    cero_x = sx / CAL_MUESTRAS;         /* promedio = suma / cantidad  */
    cero_y = sy / CAL_MUESTRAS;
    return 1;
}

/* Raíz cuadrada entera (método bit a bit). Devuelve el entero r tal que
 * r*r <= n < (r+1)*(r+1). Solo usa sumas, restas y corrimientos, así no hace
 * falta math.h ni números con decimales. */
static uint32_t raiz(uint32_t n)               /* raíz cuadrada entera */
{
    uint32_t r = 0, bit = 1u << 30;            /* mayor potencia de 4 en 32 bits */

    while (bit > n) bit >>= 2;                 /* baja hasta la potencia de 4 <= n */
    while (bit != 0u) {
        if (n >= r + bit) {
            n -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

/* Aceleración horizontal del sismo: sqrt(dx² + dy²), en cm/s² (1 mg = 0,981 cm/s²)
 * Se usa la magnitud del vector para que no importe en qué dirección se mueve
 * la mesa. El eje Z (vertical) no se usa. */
int mpu_leer_cms2(uint32_t *acel)
{
    int32_t x, y, dx, dy;
    uint32_t mg;

    if (!mpu_leer_xy_mg(&x, &y)) {
        return 0;
    }
    dx = x - cero_x;                           /* aceleración relativa al reposo */
    dy = y - cero_y;
    mg = raiz((uint32_t)(dx * dx + dy * dy));  /* Pitágoras: magnitud en mg      */
    *acel = (mg * 981u) / 1000u;               /* mg -> cm/s² (1 g = 981 cm/s²)  */
    return 1;
}