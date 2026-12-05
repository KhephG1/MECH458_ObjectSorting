#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include "linkedqueue.h"
#include <stdint.h>

#define EVENT_REFLECTIVE  1
#define EVENT_BUCKET      2
#define EVENT_PAUSE       3
#define EVENT_STOP        4

#define EVENT_POOL_SIZE 32

void event_queue_init(void);

void event_queue_push_isr(
    uint8_t event,
    uint16_t adc_min,
    uint16_t adc_samples
);

uint8_t event_queue_pop(link **node);

void event_queue_release(link *node);

extern volatile uint8_t event_queue_overflow;

#endif