#include "event_queue.h"
#include <avr/interrupt.h>
#include <avr/io.h>

static link *event_head;
static link *event_tail;

//an array based queue instead of a malloc based one
//we should never have anything close to 32 unprocessed events at one time
//Unlike dynamic allocation (malloc), no risk of memory leak or use after free 
static link event_pool[EVENT_POOL_SIZE];
static link *free_nodes[EVENT_POOL_SIZE];

static volatile uint8_t free_count = 0;
volatile uint8_t event_queue_overflow = 0;

void event_queue_init(void)
{
    setup(&event_head, &event_tail);

    free_count = EVENT_POOL_SIZE;
    event_queue_overflow = 0;

    for (uint8_t i = 0; i < EVENT_POOL_SIZE; i++)
    {
        event_pool[i].next = NULL;
        free_nodes[i] = &event_pool[i];
    }
}

void event_queue_push_isr(
    uint8_t event,
    uint16_t adc_min,
    uint16_t adc_samples)
{
    if (free_count == 0)
    {
        event_queue_overflow = 1;
        return;
    }

    link *node = free_nodes[--free_count];

    node->e.event_type = event;
    node->e.adc_min = adc_min;
    node->e.adc_samples = adc_samples;
    node->next = NULL;

    enqueue(&event_head, &event_tail, &node);
}

uint8_t event_queue_pop(link **node)
{
    uint8_t old_sreg = SREG;
    cli();

    dequeue(&event_head, node);

    if (event_head == NULL)
    {
        event_tail = NULL;
    }

    SREG = old_sreg;

    return (*node != NULL);
}

void event_queue_release(link *node)
{
    if (node == NULL)
        return;

    uint8_t old_sreg = SREG;
    cli();

    if (free_count < EVENT_POOL_SIZE)
    {
        node->next = NULL;
        free_nodes[free_count++] = node;
    }
    else
    {
        event_queue_overflow = 1;
    }

    SREG = old_sreg;
}