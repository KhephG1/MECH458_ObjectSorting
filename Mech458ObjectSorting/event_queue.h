#ifndef EVENT_QUEUE_H
#define EVENT_QUEUE_H

#include "linkedqueue.h"
#include <stdint.h>

#define EVENT_REFLECTIVE  1
#define EVENT_BUCKET      2
#define EVENT_PAUSE       3
#define EVENT_STOP        4

#define EVENT_POOL_SIZE 32

/**
 * @brief Initializes the event queue and node pool.
 *
 * Initializes the linked queue, populates the free-node pool,
 * and clears the event queue overflow flag.
 *
 * @note Must be called before using the event queue.
 */
void event_queue_init(void);

/**
 * @brief Inserts an event into the queue from an ISR.
 *
 * Allocates a node from the static free-node pool, stores the event
 * type and associated ADC metadata, and appends it to the FIFO queue.
 *
 * @param event Event identifier (EVENT_REFLECTIVE, EVENT_BUCKET,
 *              EVENT_PAUSE, or EVENT_STOP).
 * @param adc_min Minimum ADC value associated with the event.
 * @param adc_samples Number of ADC samples associated with the event.
 *
 * @note If the node pool is exhausted, the event is discarded and
 *       event_queue_overflow is set to 1.
 */
void event_queue_push_isr(
    uint8_t event,
    uint16_t adc_min,
    uint16_t adc_samples
);

/**
 * @brief Removes the oldest event from the queue.
 *
 * Retrieves the oldest queued node and stores its address through
 * the supplied pointer. The node is not returned to the free-node
 * pool until event_queue_release() is called.
 *
 * @param node Pointer to a link pointer that receives the dequeued node.
 *
 * @return 1 if an event was successfully retrieved, or 0 if the
 *         queue is empty.
 *
 * @note The caller is responsible for releasing retrieved nodes.
 */
uint8_t event_queue_pop(link **node);

/**
 * @brief Returns a dequeued node to the free-node pool.
 *
 * Clears the node's next pointer and returns it to the static
 * free-node pool for subsequent event insertion.
 *
 * @param node Pointer to the node being released.
 *
 * @note Interrupts are temporarily disabled during pool modification.
 * @note If the free-node pool is already full, the overflow flag is set.
 */
void event_queue_release(link *node);

extern volatile uint8_t event_queue_overflow;

#endif