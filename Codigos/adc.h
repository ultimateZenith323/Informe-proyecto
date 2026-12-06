/*
 * ============================================================================
 *  adc.h - Interfaz pública del módulo de la galga (XADC)
 * ============================================================================
 *
 *  QUÉ HACE
 *  --------
 *  Lee el voltaje de la galga (sensor de peso) con el XADC del Zynq y lo
 *  convierte en un solo bit de estado:
 *
 *     adc_alerta() == 1  ->  el voltaje llegó a ADC_UMBRAL_ALTO_MV o más
 *                            (hay peso sobre la cama)
 *     adc_alerta() == 0  ->  el voltaje bajó a ADC_UMBRAL_BAJO_MV o menos
 *                            (no hay peso)
 *
 *  Entre los dos umbrales el bit conserva su valor anterior (histéresis),
 *  así el ruido cerca del umbral no lo hace cambiar a cada rato.
 *
 *  CONEXIÓN
 *  --------
 *  Entrada analógica auxiliar VAUX14 del XADC, en el Pmod JA:
 *     JA1 = entrada +      JA7 = entrada -
 *  El XADC en modo unipolar mide de 0 a 1 V. No le metan más de 1 V.
 *
 *  CÓMO SE USA (desde cualquier otro .c)
 *  -------------------------------------
 *     #include "adc.h"
 *     adc_actualizar();            // leer el XADC (una vez por vuelta del lazo)
 *     if (adc_alerta()) { ... }    // consultar el bit
 *     xil_printf("%d", adc_mV());  // ver el voltaje, útil para calibrar
 *
 *  Este .h solo DECLARA las funciones; el código está en adc.c.
 * ============================================================================
 */
#ifndef ADC_H          /* "guarda de inclusión": evita que el archivo se     */
#define ADC_H          /* procese dos veces si se incluye desde varios lados */

#include <stdint.h>    /* tipos de tamaño fijo: uint32_t = entero sin signo de 32 bits */

/* Dirección base del IP "XADC Wizard" en el mapa de memoria del procesador.
 * Sale del Address Editor de Vivado: CONFÍRMENLA, si no coincide el programa
 * lee basura sin dar ningún error. */
#define XADC_BASE           0x43C00000u

/* Canal auxiliar que se lee: VAUX14 = pines JA1 (+) / JA7 (-) en la Zybo Z7. */
#define ADC_CANAL           14u

/* Umbrales de la histéresis, en milivoltios (rango posible: 0 .. 999 mV).
 * Calíbrenlos mirando adc_mV() con y sin peso encima:
 *   - ALTO: el bit pasa a 1 cuando el voltaje llega a este valor.
 *   - BAJO: el bit vuelve a 0 cuando el voltaje cae a este valor.
 * BAJO debe ser menor que ALTO; la diferencia es la "zona muerta". */
#define ADC_UMBRAL_ALTO_MV  600u    /* activa la alerta   */
#define ADC_UMBRAL_BAJO_MV  550u    /* desactiva la alerta */

/* Lee el XADC, guarda el voltaje y recalcula el bit de alerta.
 * Hay que llamarla seguido (main.c la llama en cada vuelta del lazo, ~1 ms);
 * si no se llama, adc_alerta() y adc_mV() devuelven el último valor leído. */
void     adc_actualizar(void);

/* Devuelve el bit de estado calculado en el último adc_actualizar():
 * 1 = hay peso, 0 = no hay peso. No toca el hardware. */
uint32_t adc_alerta(void);

/* Devuelve el último voltaje leído, en mV (0 ... 999). No toca el hardware. */
uint32_t adc_mV(void);

#endif /* ADC_H */