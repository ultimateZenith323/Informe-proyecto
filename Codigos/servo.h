/*
 * ============================================================================
 *  servo.h - Driver de servos con AXI Timer en modo PWM
 * ============================================================================
 *
 *  NOTA: main.c NO incluye este archivo; tiene su propia copia de estas
 *  funciones (servo_init y servo_angulo). Este driver queda como versión
 *  reutilizable. Si lo incluyen en main.c, borren la servo_init de main.c:
 *  tienen el mismo nombre y el compilador daría error.
 *
 *  QUÉ HACE
 *  --------
 *  Genera la señal de control de un servo (SG90/MG90) con un AXI Timer:
 *    - un pulso cada 20 ms (50 Hz)
 *    - el ancho del pulso define el ángulo: 500 us = 0°, 2500 us = 180°
 *
 *  Un servo = un AXI Timer. Para otro servo solo se llama servo_init()
 *  con la dirección base de otro timer.
 *
 *  CÓMO FUNCIONA EL PWM DEL AXI TIMER (manual PG079)
 *  -------------------------------------------------
 *  El AXI Timer tiene dos contadores. En modo PWM:
 *    - Contador 0 (TLR0) define el PERÍODO de la señal.
 *    - Contador 1 (TLR1) define cuánto tiempo está la señal en ALTO.
 *  La salida PWM0 del timer es la que va al pin del servo.
 *
 *  CÓMO SE USA
 *  -----------
 *     servo_t s1;
 *     servo_init(&s1, 0x42800000u, 0);   // timer en esa dirección, empieza en 0°
 *     servo_set_angle(&s1, 90);          // mover a 90°
 *
 *  Todas las funciones son "static inline": su código completo vive en este
 *  .h y no hace falta un servo.c.
 * ============================================================================
 */
#ifndef SERVO_H
#define SERVO_H

#include <stdint.h>    /* uint32_t, uintptr_t */

/* ---------- Parámetros de la señal ---------- */
#define SERVO_CLK_HZ      50000000u   /* reloj del timer: FCLK_CLK0 = 50 MHz */
#define SERVO_PERIOD_US   20000u      /* 20 ms -> 50 Hz                      */
#define SERVO_PULSE_MIN   500u    /* ancho de pulso para 0 grados   (us) */
#define SERVO_PULSE_MAX   2500u   /* ancho de pulso para 180 grados (us) */

#define SERVO_ANGLE_MIN   0u
#define SERVO_ANGLE_MAX   180u

/* Offsets y bits del AXI Timer (PG079) */
#define TCSR0_OFF  0x00u    /* control/estado del contador 0 */
#define TLR0_OFF   0x04u    /* valor de carga del contador 0 (período) */
#define TCSR1_OFF  0x10u    /* control/estado del contador 1 */
#define TLR1_OFF   0x14u    /* valor de carga del contador 1 (pulso en alto) */

/* Bits del registro TCSR (control) */
#define TCSR_UDT   (1u << 1)    /* cuenta hacia abajo                       */
#define TCSR_GENT  (1u << 2)    /* habilita la salida externa del contador  */
#define TCSR_ARHT  (1u << 4)    /* auto-recarga al llegar al final          */
#define TCSR_LOAD  (1u << 5)    /* copia TLR al contador                    */
#define TCSR_ENT   (1u << 7)    /* enciende el contador                     */
#define TCSR_PWMA  (1u << 9)    /* modo PWM                                 */

/* Convierte microsegundos en ciclos de reloj: a 50 MHz, 1 us = 50 ciclos */
#define US_TO_TICKS(us)  ((SERVO_CLK_HZ / 1000000u) * (us))

/* Datos de un servo */
typedef struct {
    uintptr_t base;    /* direccion base del AXI Timer */
    uint32_t  angle;   /* ultimo angulo ordenado       */
} servo_t;

/* Escribe 'val' en el registro que está 'off' bytes después de la base
 * del timer de este servo. */
static inline void servo_reg_write(servo_t *s, uint32_t off, uint32_t val)
{
    *(volatile uint32_t *)(s->base + off) = val;
}

/* Mueve el servo al ángulo pedido (0..180) de inmediato.
 * Calcula el ancho de pulso con una regla de tres:
 *    pulse_us = 500 + (2500 - 500) * angle / 180
 * y lo escribe en TLR1. El timer usa el valor nuevo desde el siguiente período. */
static inline void servo_set_angle(servo_t *s, uint32_t angle)
{
    if (angle > SERVO_ANGLE_MAX) angle = SERVO_ANGLE_MAX;   /* límite de seguridad */
    s->angle = angle;

    uint32_t pulse_us = SERVO_PULSE_MIN +
        ((SERVO_PULSE_MAX - SERVO_PULSE_MIN) * angle) / SERVO_ANGLE_MAX;

    /* El "- 2" compensa los 2 ciclos extra que el timer cuenta al recargar
     * (fórmula del manual PG079). */
    servo_reg_write(s, TLR1_OFF, US_TO_TICKS(pulse_us) - 2u);
}

/* Configura el timer en modo PWM y deja el servo en 'angle'.
 * El orden de los pasos importa: primero detener, luego cargar valores,
 * luego configurar el modo y por último encender. */
static inline void servo_init(servo_t *s, uintptr_t timer_base, uint32_t angle)
{
    const uint32_t cfg = TCSR_UDT | TCSR_GENT | TCSR_ARHT | TCSR_PWMA;

    s->base = timer_base;

    /* 1) Detener ambos contadores */
    servo_reg_write(s, TCSR0_OFF, 0);
    servo_reg_write(s, TCSR1_OFF, 0);

    /* 2) Período (20 ms) en TLR0 y ancho de pulso inicial en TLR1 */
    servo_reg_write(s, TLR0_OFF, US_TO_TICKS(SERVO_PERIOD_US) - 2u);
    servo_set_angle(s, angle);

    /* 3) Copiar TLR0/TLR1 a los contadores */
    servo_reg_write(s, TCSR0_OFF, TCSR_LOAD);
    servo_reg_write(s, TCSR1_OFF, TCSR_LOAD);

    /* 4) Quitar LOAD y dejar el modo PWM configurado */
    servo_reg_write(s, TCSR0_OFF, cfg);
    servo_reg_write(s, TCSR1_OFF, cfg);

    /* 5) Encender los dos contadores: empieza a salir la señal */
    servo_reg_write(s, TCSR0_OFF, cfg | TCSR_ENT);
    servo_reg_write(s, TCSR1_OFF, cfg | TCSR_ENT);
}

#endif /* SERVO_H */