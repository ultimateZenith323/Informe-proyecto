/*
 * ============================================================================
 *  motor.h - Motorreductores DC con puente H (L298N mini / HG7881)
 * ============================================================================
 *
 *  NOTA: main.c NO incluye este archivo; mueve los motores de la cúpula
 *  escribiendo directamente el GPIO (MOTOR_REG). Este driver queda como
 *  versión reutilizable.
 *
 *  QUÉ HACE
 *  --------
 *  Controla el sentido de giro de hasta dos motores DC. Cada motor usa
 *  2 pines de dirección (IN_A, IN_B) tomados de un AXI GPIO de salida:
 *
 *     IN_B IN_A
 *      0    0   = parado (rueda libre)
 *      0    1   = adelante
 *      1    0   = atrás
 *      1    1   = se evita aquí (en el L298N/HG7881 es freno en seco;
 *                 main.c sí lo usa a propósito como CUPULA_FRENO)
 *
 *  No controla la velocidad: el motor va a toda marcha o parado.
 *
 *  Mapa de bits del GPIO:  bit0,bit1 -> motor 1  |  bit2,bit3 -> motor 2
 *
 *  CÓMO SE USA
 *  -----------
 *     motor_t m1, m2;
 *     motor_init(&m1, 0x41210000u, 0);   // motor 1 en los bits 0-1
 *     motor_init(&m2, 0x41210000u, 2);   // motor 2 en los bits 2-3
 *     motor_set(&m1, MOTOR_FORWARD);
 * ============================================================================
 */
#ifndef MOTOR_H
#define MOTOR_H

#include <stdint.h>

/* Registros del AXI GPIO (canal 1) */
#define MOTOR_GPIO_DATA_OFF  0x00u    /* valor de los pines            */
#define MOTOR_GPIO_TRI_OFF   0x04u    /* dirección: 0 = salida         */

/* Sentido de giro. El número es exactamente el patrón de 2 bits que se
 * escribe en los pines IN_B/IN_A del motor. */
typedef enum {
    MOTOR_STOP    = 0,      /* 00 */
    MOTOR_FORWARD = 1,      /* 01 */
    MOTOR_REVERSE = 2       /* 10 */
} motor_dir_t;

/* Datos de un motor */
typedef struct {
    uintptr_t gpio_base;   /* AXI GPIO de los motores */
    uint32_t  shift;       /* 0 para motor 1, 2 para motor 2 */
    motor_dir_t dir;       /* último sentido ordenado */
} motor_t;

/* Copia local de los pines (evita leer-modificar-escribir el GPIO).
 * Los dos motores comparten el mismo registro; esta copia guarda el valor
 * de los 4 bits para poder cambiar los de un motor sin tocar los del otro.
 * OJO: al ser "static" dentro de un .h, cada archivo .c que lo incluya
 * tiene su propia copia. Úsenlo desde un solo .c. */
static uint32_t motor_pins_shadow = 0;

/* Escribe la copia completa de los pines en el GPIO. */
static inline void motor_pins_write(uintptr_t base)
{
    *(volatile uint32_t *)(base + MOTOR_GPIO_DATA_OFF) = motor_pins_shadow;
}

/* Cambia el sentido de un motor. */
static inline void motor_set(motor_t *m, motor_dir_t dir)
{
    m->dir = dir;
    /* Borra los 2 bits de este motor: ~(0b11 << shift) tiene 0 solo ahí */
    motor_pins_shadow &= ~(0x3u << m->shift);
    /* Pone el patrón nuevo en esos 2 bits */
    motor_pins_shadow |= ((uint32_t)dir & 0x3u) << m->shift;
    /* Lo envía al hardware */
    motor_pins_write(m->gpio_base);
}

/* Prepara un motor: guarda su GPIO y posición de bits, pone los pines como
 * salida y lo deja parado. */
static inline void motor_init(motor_t *m, uintptr_t gpio_base, uint32_t shift)
{
    m->gpio_base = gpio_base;
    m->shift     = shift;
    /* Todos los pines como salida (TRI = 0). Si el IP esta en
       "All Outputs" esta escritura es inofensiva. */
    *(volatile uint32_t *)(gpio_base + MOTOR_GPIO_TRI_OFF) = 0;
    motor_set(m, MOTOR_STOP);
}

#endif /* MOTOR_H */