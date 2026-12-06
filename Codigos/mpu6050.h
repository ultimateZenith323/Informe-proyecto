/*
 * ============================================================================
 *  mpu6050.h - Interfaz pública del acelerómetro MPU6050
 * ============================================================================
 *
 *  QUÉ HACE
 *  --------
 *  Habla con el acelerómetro MPU6050 por I2C y entrega la aceleración
 *  horizontal de la mesa en cm/s². Con ese número main.c calcula el nivel
 *  del sismo.
 *
 *  El I2C está hecho "a mano" (bit-banging): en vez de usar un controlador
 *  I2C, el programa sube y baja los pines SCL y SDA uno por uno a través de
 *  un AXI GPIO. Es el mismo I2C del código de prueba que ya funcionó, pero
 *  escribiendo directo a los registros del GPIO (como el resto de main.c),
 *  sin el driver XGpio.
 *
 *  CONEXIÓN
 *  --------
 *  axi_gpio_2 (puerto MPU6050_tri_io, 2 bits tri-estado):
 *     bit 0 = SCL -> JE3      bit 1 = SDA -> JE4
 *  El bus necesita resistencias pull-up en SCL y SDA (el módulo GY-521
 *  normalmente ya las trae).
 *
 *  CÓMO SE USA
 *  -----------
 *     mpu_iniciar();          // detecta el sensor y lo configura (±2 g)
 *     mpu_calibrar();         // con la mesa QUIETA: guarda el "cero" de X e Y
 *     mpu_leer_cms2(&a);      // aceleración horizontal en cm/s² (sin el cero)
 *
 *  Todas devuelven 1 si salió bien y 0 si el sensor no respondió.
 * ============================================================================
 */
#ifndef MPU6050_H
#define MPU6050_H

#include <stdint.h>    /* uint32_t, int32_t, uint8_t ... */

/* Dirección base de axi_gpio_2 (el GPIO de SCL/SDA).
 * CONFÍRMENLA en el Address Editor de Vivado. */
#define MPU_GPIO_BASE   0x41220000u

/* Retardo de cada medio paso del I2C, en vueltas de un lazo vacío.
 * Define la velocidad del bus: más grande = más lento pero más seguro.
 * 3000 es el valor del código de prueba que ya funcionó; con él una lectura
 * completa tarda unos milisegundos. Si quieren leer más rápido, prueben
 * con 1000. */
#define I2C_RETARDO     3000

/* Detecta el sensor (registro WHO_AM_I) y lo configura:
 * lo despierta, activa un filtro pasa-bajos de 44 Hz y pone el rango ±2 g. */
int mpu_iniciar(void);

/* Promedia varias lecturas con la mesa quieta y guarda ese valor como el
 * "cero" de cada eje. Hay que llamarla después de mpu_iniciar(). */
int mpu_calibrar(void);

/* Lectura cruda de los ejes X e Y en mg (milésimas de g; 1000 mg = 1 g).
 * NO resta el cero. Los resultados se devuelven en *x_mg y *y_mg. */
int mpu_leer_xy_mg(int32_t *x_mg, int32_t *y_mg);

/* Aceleración horizontal del sismo en cm/s²:
 * magnitud del vector (X - cero_x, Y - cero_y). Se devuelve en *acel. */
int mpu_leer_cms2(uint32_t *acel);

#endif /* MPU6050_H */