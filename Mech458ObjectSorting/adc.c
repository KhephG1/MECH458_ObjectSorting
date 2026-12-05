/* adc.c
 * ADC driver for the ATmega328P
 * - Supports 8-bit and 10-bit ADC resolution
 * - Configurable ADC reference voltage (AREF, AVCC, internal 1.1V, or 2.56V)
 * - One-shot and continuous conversion modes
 * - Optional ADC conversion-complete interrupt
 * - Converts ADC codes to voltage
 *
 * The ADC operates with a prescaler of 16 for 8-bit resolution and 64 for
 * 10-bit resolution. In continuous mode, conversions are triggered
 * automatically and the ADC ISR stores the latest result in ADC_result.
 *
 * MECH 458, Fall 2026, Khephren Gould & Clifton Tollefson
 */

#include "adc.h"
#include "lcd.h"
#include <avr/interrupt.h>
#include <avr/io.h>
#define V_AREF (5)
volatile uint8_t bitwidth = 0;
volatile uint8_t adc_mode = 0;
volatile uint8_t adc_vref = 0;
volatile uint16_t ADC_result = 0;
volatile uint8_t ADC_result_flag = 0;

static volatile uint8_t capture_active = 0;

static volatile uint16_t capture_min = 1023;
static volatile uint16_t capture_samples = 0;

#define ADC_SAMPLE_OCR2A 38

int16_t init_adc(ADC_MODE_t mode, ADC_VREF_t vref, ADC_INTERRUPT_STATUS_t irq,
                 ADC_BITWIDTH_t bits)
{
    ADCSRA |= _BV(ADEN); // enable ADC
    // configure the ADC reference voltage
    switch (vref)
    {
    // AVCC (5V)
    case AVCC:
        ADMUX |= _BV(REFS0);
        break;
    // External provided reference
    case AREF:
        break;
    // internal 1.1v ref
    case V1_1:
        ADMUX |= _BV(REFS1);
        break;
    case V2_56:
        ADMUX |= _BV(REFS1) | _BV(REFS0);
        break;
    default:
        return -1;
    }
    // left justify data for 8 bits (read ADCH only)
    if (bits == ADC_8_BITS)
    {
        ADMUX |= _BV(ADLAR);
        // presclaer of 16
        ADCSRA |= _BV(ADPS2);
        bitwidth = 8;
    }
    else
    {
        bitwidth = 10;
        // prescaler of 64
        ADCSRA |= _BV(ADPS1) | _BV(ADPS2);
    }
    if (irq == ADC_IRQ_ENABLE)
    {
        ADCSRA |= _BV(ADIE); // enable interrupt of ADC
    }
    if (mode == CONTINUOUS)
    {
        ADCSRA |= _BV(ADATE);
        ADCSRA |= _BV(ADIE); // enable interrupt of ADC
        // start first conversion
        ADCSRA |= _BV(ADSC);
    }
    adc_vref = vref;
    adc_mode = mode;
    return 0;
}

int16_t read_adc()
{
    if (adc_mode == CONTINUOUS)
    {

        if (ADC_result_flag)
        {
            ADC_result_flag = 0;
            return ADC_result;
        }
        else
        {
            return -1;
        }
    }
    else
    {
        // one shot
        // start conversion
        ADCSRA |= _BV(ADSC);
        while (ADC_result_flag == 0)
            ; // poll for conv complete
        if (bitwidth == 8)
        {
            return ADCH;
        }
        else
        {
            return ADC;
        }
    }
}
// a function to convert adc code (8 or 16 bits) to volts
//  takes: adc code
//  returns: voltage at adc pin in volts
//  notes: see datasheet page 280 at top for formula
float adc_code_to_volts(int16_t adc_code)
{
    switch (adc_vref)
    {
    case AVCC:
        return (adc_code * 5.0f) / 1024.0f;
        break;
    case AREF:
        return (adc_code * (float)V_AREF) / 1024.0f;
        break;
    case V1_1:
        return (adc_code * 1.1f) / 1024.0f;
        break;
    case V2_56:
        return (adc_code * 2.56f) / 1024.0f;
        break;
    default:
        break;
    }
    return 0.0f;
}



int16_t init_adc_timed_capture(ADC_VREF_t vref)
{
    uint8_t ref_bits;

    switch (vref)
    {
        case AVCC:
            ref_bits = _BV(REFS0);
            break;

        case AREF:
            ref_bits = 0;
            break;

        case V1_1:
            ref_bits = _BV(REFS1);
            break;

        case V2_56:
            ref_bits = _BV(REFS1) | _BV(REFS0);
            break;

        default:
            return -1;
    }

    // ADC0, right adjusted, 10-bit conversion
    ADMUX = ref_bits;

    // ADC0 does not require MUX5.
    // Disable automatic triggering.
    ADCSRB &= ~(
        _BV(MUX5) |
        _BV(ADTS2) |
        _BV(ADTS1) |
        _BV(ADTS0)
    );

    // Enable ADC and ADC interrupt.
    // Prescaler = 64, giving 125 kHz ADC clock.
    ADCSRA = _BV(ADEN) |
             _BV(ADIE) |
             _BV(ADPS2) |
             _BV(ADPS1);

    ADCSRA |= _BV(ADIF);

    bitwidth = 10;
    adc_mode = ONE_SHOT;
    adc_vref = vref;

    ADC_result = 0;
    ADC_result_flag = 0;

    capture_active = 0;
    capture_min = 1023;
    capture_samples = 0;

    // Configure Timer 2 in CTC mode.
    // Timer is initially stopped.
    TCCR2B = 0;
    TCCR2A = _BV(WGM21);

    TCNT2 = 0;
    OCR2A = ADC_SAMPLE_OCR2A;

    TIMSK2 = 0;
    TIFR2 = _BV(OCF2A);

    return 0;
}

void adc_capture_begin_isr(void)
{
    if (capture_active)
        return;

    capture_min = 1023;
    capture_samples = 0;
    capture_active = 1;

    // Reset the sampling timer.
    TCNT2 = 0;
    TIFR2 = _BV(OCF2A);

    // Enable Timer 2 compare interrupt.
    TIMSK2 |= _BV(OCIE2A);

    // Start Timer 2 with a 1024 prescaler.
    TCCR2B = _BV(CS22) |
             _BV(CS21) |
             _BV(CS20);

    // Take the first sample immediately.
    if (!(ADCSRA & _BV(ADSC)))
    {
        ADCSRA |= _BV(ADSC);
    }
}

uint8_t adc_capture_end_isr(
    uint16_t *minimum,
    uint16_t *samples)
{
    if (!capture_active)
        return 0;

    capture_active = 0;

    // Stop Timer 2.
    TCCR2B = 0;
    TIMSK2 &= ~_BV(OCIE2A);

    *minimum = capture_min;
    *samples = capture_samples;

    return 1;
}

ISR(TIMER2_COMPA_vect)
{
    if (capture_active &&
        !(ADCSRA & _BV(ADSC)))
    {
        ADCSRA |= _BV(ADSC);
    }
}

ISR(ADC_vect)
{
    uint16_t reading = ADC;

    ADC_result = reading;
    ADC_result_flag = 1;

    if (capture_active)
    {
        if (reading < capture_min)
        {
            capture_min = reading;
        }
        capture_samples++;
    }
}