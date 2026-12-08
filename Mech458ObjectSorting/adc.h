/* adc.h
 * ADC driver for the ATmega328P
 * - Supports 8-bit and 10-bit ADC resolution
 * - Configurable ADC reference voltage (AREF, AVCC, internal 1.1V, or 2.56V)
 * - One-shot and continuous conversion modes (continuous conversion uses Timer 2 to set the sampling rate)
 * - Optional ADC conversion-complete interrupt
 * - Converts ADC codes to voltage
 *
 * MECH 458, Fall 2026, Khephren Gould & Clifton Tollefson
 */
#ifndef ADC_H
#define ADC_H
#include "avr/io.h"

typedef enum
{
    AREF = 0,
    AVCC = 1,
    V1_1 = 2,
    V2_56 = 3,
} ADC_VREF_t;

typedef enum
{
    ADC_8_BITS = 1,
    ADC_10_BITS = 0
} ADC_BITWIDTH_t;

typedef enum
{
    ONE_SHOT = 0,
    CONTINUOUS = 1,
} ADC_MODE_t;

typedef enum
{
    ADC_IRQ_ENABLE = 1,
    ADC_IRQ_DISABLE = 0,
} ADC_INTERRUPT_STATUS_t;

/**
 * @brief Reads the ADC conversion result.
 *
 * In ONE_SHOT mode, starts a conversion and blocks until it completes.
 * In CONTINUOUS mode, returns the latest conversion result if available.
 * The result-available flag is cleared when the result is read.
 *
 * @return ADC conversion code (0–255 for 8-bit or 0–1023 for 10-bit
 *         resolution), or -1 if no result is available in continuous mode.
 */
int16_t read_adc(void);

/**
 * @brief Converts an ADC conversion code into an input voltage.
 *
 * Calculates the estimated voltage at the ADC input using the reference
 * voltage and resolution configured by init_adc().
 *
 * @param adc_code ADC conversion result (0–255 for 8-bit or 0–1023
 *                 for 10-bit resolution).
 *
 * @return Estimated ADC input voltage in volts.
 */
float adc_code_to_volts(int16_t adc_code);

/**
 * @brief Initializes and configures the ADC peripheral.
 *
 * Configures the ADC reference voltage, conversion resolution,
 * operating mode, and conversion-complete interrupt according to
 * the selected configuration.
 *
 * @return Status code indicating whether ADC initialization succeeded.
 */
int16_t init_adc(void);

/**
 * @brief Begins an ADC capture operation from an ISR.
 *
 * Initializes the capture state used to accumulate ADC measurements,
 * including the minimum ADC value and sample count.
 */
void adc_capture_begin(void);

/**
 * @brief Ends an ADC capture operation and retrieves its measurements.
 *
 * Returns the minimum ADC value and total number of samples collected
 * during the capture interval.
 *
 * @param minimum Pointer to receive the minimum ADC value.
 * @param samples Pointer to receive the number of samples collected.
 *
 * @return 1 if the capture results were successfully retrieved,
 *         or 0 if the operation could not be completed.
 */
uint8_t adc_capture_end(
    uint16_t *minimum,
    uint16_t *samples
);

#endif