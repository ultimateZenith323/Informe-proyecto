/*
 * ============================================================================
 *  adc.c - Lectura del XADC y bit de alerta con histéresis
 * ============================================================================
 *  Implementa las tres funciones declaradas en adc.h. Accede al XADC
 *  escribiendo/leyendo directamente sus registros por AXI4-Lite (sin el
 *  driver XSysMon de Xilinx).
 * ============================================================================
 */
#include "adc.h"

/* REG(base, off): convierte una dirección de memoria en un "registro" de
 * 32 bits que se puede leer como una variable.
 *   - (base) + (off)          -> dirección final del registro
 *   - (uintptr_t)             -> la trata como número del tamaño de un puntero
 *   - (volatile uint32_t *)   -> puntero a 32 bits; "volatile" obliga al
 *                                compilador a leer el hardware CADA vez, sin
 *                                guardar el valor en caché ni optimizarlo
 *   - el * de afuera          -> accede al contenido de esa dirección      */
#define REG(base, off)  (*(volatile uint32_t *)(uintptr_t)((base) + (off)))

/* Registros del XADC por AXI4-Lite (manual PG091): cada registro interno
 * del XADC (dirección DRP) aparece en  0x200 + 4 * dirección_DRP.
 * El resultado de VAUX0 está en la dirección DRP 0x10 -> 0x200 + 0x40 = 0x240,
 * y cada canal siguiente está 4 bytes después:
 *   XADC_VAUX(14) -> 0x240 + 4*14 = 0x278                                    */
#define XADC_VAUX(n)    REG(XADC_BASE, 0x240u + 4u * (n))

/* Estado privado del módulo. "static" fuera de una función significa que la
 * variable solo existe dentro de este archivo: los demás .c no pueden
 * modificarla, solo leerla a través de adc_alerta() y adc_mV(). */
static uint32_t alerta    = 0;   /* bit de salida: 1 = hay peso              */
static uint32_t ultimo_mv = 0;   /* último voltaje convertido, en mV         */

/* ----------------------------------------------------------------------------
 * adc_actualizar(): lee el canal, convierte a mV y actualiza el bit.
 * ---------------------------------------------------------------------------- */
void adc_actualizar(void)
{
    /* El XADC entrega 12 bits de dato alineados a la izquierda dentro de
     * 16 bits (bits 15..4). Se toman los 16 bits bajos del registro
     * (& 0xFFFF) y se corren 4 posiciones a la derecha (>> 4).
     * Resultado: "code" va de 0 a 4095. */
    uint32_t code = (XADC_VAUX(ADC_CANAL) & 0xFFFFu) >> 4;

    /* Conversión a milivoltios. En modo unipolar el fondo de escala es 1 V:
     *   code = 0     -> 0 mV
     *   code = 4095  -> 4095 * 1000 / 4096 = 999 mV
     * Se multiplica primero y se divide después para no perder precisión
     * (todo es aritmética entera, sin decimales). */
    ultimo_mv = (code * 1000u) / 4096u;

    /* Comparador con histéresis: el bit no "tiembla" cerca del umbral.
     *   - Si estaba en 0, solo sube cuando el voltaje llega al umbral ALTO.
     *   - Si estaba en 1, solo baja cuando el voltaje cae al umbral BAJO.
     *   - Entre BAJO y ALTO no cambia: se queda como estaba.            */
    if (!alerta && ultimo_mv >= ADC_UMBRAL_ALTO_MV) {
        alerta = 1;
    } else if (alerta && ultimo_mv <= ADC_UMBRAL_BAJO_MV) {
        alerta = 0;
    }
}

/* ----------------------------------------------------------------------------
 * adc_alerta(): devuelve el bit calculado (no lee el hardware).
 * ---------------------------------------------------------------------------- */
uint32_t adc_alerta(void)
{
    return alerta;
}

/* ----------------------------------------------------------------------------
 * adc_mV(): devuelve el último voltaje en mV (no lee el hardware).
 * Sirve para imprimirlo por la UART y calibrar los umbrales.
 * ---------------------------------------------------------------------------- */
uint32_t adc_mV(void)
{
    return ultimo_mv;
}