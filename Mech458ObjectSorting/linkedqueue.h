/*
 * linkedqueue.h
 * FIFO queue of classified objects for the ATmega2560 sorting project
 * - Singly linked list with head and tail pointers, each node holding an
 *   element (an ObjectType plus a stage field)
 * - An object is enqueued when the reflective sensor classifies it and
 *   dequeued when the exit sensor sees it, so the queue order matches the
 * order of objects on the belt
 * - Nodes are heap allocated with malloc in initLink() and freed by the
 * caller after dequeue(), or by clearQueue()
 *
 * MECH 458, Fall 2026, Khephren Gould & Clifton Tollefson
 */

#ifndef LINKEDQUEUE_H
#define LINKEDQUEUE_H

#include "myutils.h"

/* element
 * The data stored in one queue node.
 *
 * itemCode: The object type (BLACK, ALUMINIUM, WHITE or STEEL)
 * stage: Additional object state; not currently used by the sorter.
 */
typedef struct
{
    ObjectType itemCode;
    char stage;
    uint8_t event_type;
    uint16_t adc_min;
    uint16_t adc_samples;
} element;

/* link
 * One queue node containing an element and a pointer to the next node toward
 * the tail. The next pointer is NULL for the final node.
 */
typedef struct link
{
    element e;
    struct link *next;
} link;


/**
 * @brief Allocates and initializes a new queue node.
 *
 * Allocates memory for a new link using malloc() and stores its address
 * through newLink. The next pointer is initialized to NULL, but the
 * element fields are left uninitialized.
 *
 * @param newLink Address of the pointer that receives the allocated node.
 *
 * @note with great power comes great responsibility
 * @note The caller owns the allocated node and must eventually free it
 *       or transfer ownership to the queue using enqueue().
 * @note The caller should check whether *newLink is NULL in case malloc()
 *       fails.
 */
void initLink(link **newLink);


/**
 * @brief Removes all nodes from the queue and frees their memory.
 *
 * Traverses the queue, freeing every allocated node. Both the head
 * and tail pointers are set to NULL after clearing.
 *
 * @param h Address of the queue head pointer.
 * @param t Address of the queue tail pointer.
 *
 * @note All nodes previously belonging to the queue are freed.
 */
void setup(link **h, link **t);


/**
 * @brief Removes all nodes from the queue and frees their memory.
 *
 * Traverses the queue, freeing every allocated node. Both the head
 * and tail pointers are set to NULL after clearing.
 *
 * @param h Address of the queue head pointer.
 * @param t Address of the queue tail pointer.
 *
 * @note All nodes previously belonging to the queue are freed.
 */
void clearQueue(link **h, link **t);

/**
 * @brief Adds a node to the end of the FIFO queue.
 *
 * Appends the supplied node by updating the tail pointer. If the
 * queue is empty, the new node becomes both the head and tail.
 *
 * @param h Address of the queue head pointer.
 * @param t Address of the queue tail pointer.
 * @param nL Address of the pointer to the node being added.
 *
 * @note Ownership of the node is transferred to the queue.
 *       The caller must not independently free or reuse the node
 *       while it remains in the queue.
 */
void enqueue(link **h, link **t, link **nL);

/**
 * @brief Removes the node at the front of the FIFO queue.
 *
 * Detaches the head node from the queue and returns its address
 * through deQueuedLink. The node is not freed.
 *
 * @param h Address of the queue head pointer.
 * @param deQueuedLink Address of the pointer that receives the removed node.
 *
 * @note The caller is responsible for freeing the returned node
 *       when finished.
 * @note If the queue becomes empty, the head pointer is set to NULL.
 */
void dequeue(link **h, link **deQueuedLink);

/**
 * @brief Retrieves the element at the front of the queue.
 *
 * Returns the element stored in the head node without removing
 * that node from the queue.
 *
 * @param h Address of the queue head pointer.
 *
 * @return Element stored at the front of the queue.
 *
 */
element firstValue(link **h);

/**
 * @brief Checks whether the queue is empty.
 *
 * @param h Address of the queue head pointer.
 *
 * @return Nonzero if the queue is empty, or 0 otherwise.
 */
char isEmpty(link **h);

/**
 * @brief Checks whether the queue is empty.
 *
 * @param h Address of the queue head pointer.
 *
 * @return Nonzero if the queue is empty, or 0 otherwise.
 */
int size(link **h, link **t);

#endif