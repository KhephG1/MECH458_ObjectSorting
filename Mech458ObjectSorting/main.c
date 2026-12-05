


#include "adc.h"
#include "breadboard_io.h"
#include "dcmotor.h"
#include "lcd.h"
#include "linkedqueue.h"
#include "mtimer.h"
#include "myutils.h"
#include "stepper.h"
#include "event_queue.h"
#include <avr/interrupt.h>
#include <avr/io.h>
#include <stdlib.h>


#define EV_REFLECTIVE _BV(0)
#define EV_BUCKET     _BV(1)
#define EV_PAUSE      _BV(2)
#define EV_STOP       _BV(3)

#define DEBOUNCE_MS (60)

// global variable holds current state of system
volatile uint8_t pending_events = 0;
volatile uint8_t paused_flag = 1;

volatile uint16_t min_Reading = 1023;

volatile uint16_t button_1_debounce = 0;
volatile uint8_t button_1_wait_release = 0;

//debugging
volatile uint8_t reflective_interrupt_count = 0;
volatile uint8_t bucket_interrupt_count = 0;

link *head;
link *tail;

static link *measurement_head;
static link *measurement_tail;

static uint8_t wh_count = 0;
static uint8_t bl_count = 0;
static uint8_t al_count = 0;
static uint8_t st_count = 0;

static uint8_t pending_bucket_requests = 0;
static uint8_t pending_pause_events = 0;
static uint8_t stop_request_pending = 0;

static uint8_t system_paused = 0;
static uint8_t stop_armed = 0;
static uint8_t task_fault = 0;

static void reflective_task(void);
static void control_task(void);
static void stop_task(void);
static void reflective_task(void);
static void event_task(void);
static void bucket_task(void);

static void pause_task(void);
typedef enum
{
    BUCKET_IDLE,
    OBJECT_FALLING,
    BUCKET_MOVING,
    BUCKET_COMPLETE
} BucketState;

typedef enum {
    PAUSE_IDLE,
    PAUSE_DEBOUNCE_PRESS,
    PAUSE_WAIT_RELEASE,
    PAUSE_DEBOUNCE_RELEASE
} PauseState;

static PauseState pause_state = PAUSE_IDLE;

static volatile uint8_t pause_edge_pending = 0;
static uint32_t pause_timer = 0;


static BucketState bucket_state = BUCKET_IDLE;

static link *active_object = NULL;
static ObjectType active_target;
static table_entry active_entry;

static uint32_t bucket_deadline;


int main(void)
{
    CLKPR = 0x80;
    CLKPR = 0x01;

    cli();

    setup(&head, &tail);
    setup(&measurement_head, &measurement_tail);

    event_queue_init();

    init_breadboard_io();
    init_dcmotor(DUTY_PERCENT, PRESCALER_3kHZ);

    if (init_adc_timed_capture(AVCC) != 0)
    {
        while (1);
    }

    InitLCD(LS_BLINK | LS_ULINE);
    LCDClear();

    LCDWriteStringXY(0, 0, "L Button");
    LCDWriteStringXY(0, 1, "to Start!");

    sei();

    while ((PIND & 0x02) != 0);

    LCDClear();
    LCDWriteStringXY(0, 0, "Started: Homing");

    uTimer(50000);

    while ((PIND & 0x02) == 0);

    uTimer(50000);

    home_on_black();

    LCDClear();
    stepper_async_init();
    init_system_tick();

    // INT0: Rising edge
    // INT1: Falling edge
    // INT2: Any logical change
    // INT3: Falling edge

    EICRA = 0;
    EICRA |=
        _BV(ISC00) | _BV(ISC01) |
        _BV(ISC11) |
        _BV(ISC20) |
        _BV(ISC31);

    EIFR = _BV(INTF0) |
           _BV(INTF1) |
           _BV(INTF2) |
           _BV(INTF3);

    EIMSK |= _BV(INT0) |
             _BV(INT1) |
             _BV(INT2) |
             _BV(INT3);

    forward();

    sei();

    for (;;)
    {
        if (event_queue_overflow || task_fault)
        {
            break_hi();
            cli();

            LCDClear();
            LCDWriteStringXY(0, 0, "TASK FAULT");

            while (1);
        }

        event_task();
        bucket_task();
        reflective_task();
        control_task();
        pause_task();
        stop_task();
        //button 2 is a kill switch. no need to reenable interrupt
    }
}

static void event_task(void)
{
    link *event_node = NULL;

    if (!event_queue_pop(&event_node))
        return;

    switch (event_node->e.event_type)
    {
        case EVENT_REFLECTIVE:

            event_node->next = NULL;
            //reflective stage done -> enqueue measurement into measurement queue
            enqueue(
                &measurement_head,
                &measurement_tail,
                &event_node
            );

            return;

        case EVENT_BUCKET:
            pending_bucket_requests++;
            break;
        case EVENT_PAUSE:

            pending_pause_events++;
            break;

        case EVENT_STOP:

            stop_request_pending = 1;
            break;
    }

    event_queue_release(event_node);
}

static void reflective_task(void)
{
    link *record = NULL;

    dequeue(&measurement_head, &record);

    if (record == NULL)
        return;

    if (isEmpty(&measurement_head))
    {
        measurement_tail = NULL;
    }

    if (record->e.adc_samples != 0)
    {
        link *NewLink = NULL;
        initLink(&NewLink);

        if (NewLink == NULL)
        {
            event_queue_release(record);
            task_fault = 1;
            return;
        }

        uint16_t minimum = record->e.adc_min;
        if(!stop_armed){
            LCDClear();
            LCDWriteStringXY(0, 0, "CODE:");
            LCDWriteIntXY(7, 0, minimum, 4);
        }
        if (minimum < 283)
        {
            NewLink->e.itemCode = ALUMINIUM;
            if(!stop_armed){
                LCDWriteStringXY(0, 1, "ALUMINIUM");
            }
        }
        else if (minimum < 727)
        {
            NewLink->e.itemCode = STEEL;
            if(!stop_armed){
                LCDWriteStringXY(0, 1, "STEEL");
            }
        }
        else if (minimum < 960)
        {
            NewLink->e.itemCode = WHITE;
            if(!stop_armed){
                LCDWriteStringXY(0, 1, "WHITE");
            }
        }
        else
        {
            NewLink->e.itemCode = BLACK;
            if(!stop_armed){
                LCDWriteStringXY(0, 1, "BLACK");
            }

        }

        enqueue(&head, &tail, &NewLink);
    }

    event_queue_release(record);
}
static void control_task(void)
{
    if (pending_pause_events != 0)
    {
        pending_pause_events--;

        system_paused = !system_paused;

        if (system_paused)
        {
            break_hi();
             uint8_t length = size(&head, &tail);
            LCDClear();
            LCDWriteStringXY(0,0,"W: B: S: A: U:");
            LCDWriteIntXY(0,1,wh_count,2);
            LCDWriteIntXY(3,1,bl_count,2);
            LCDWriteIntXY(6,1,st_count,2);
            LCDWriteIntXY(9,1,al_count,2);
            LCDWriteIntXY(12,1,length,2);
        }
        else if (bucket_state == BUCKET_IDLE)
        {
            LCDClear();
            forward();
        }
    }

    if (stop_request_pending)
    {
        stop_request_pending = 0;

        LCDClear();
        LCDWriteStringXY(0, 0, "Stop in 5s");

        mstartTimerOneShot(5000);
        stop_armed = 1;
    }
}

static void bucket_task(void)
{
    switch (bucket_state)
    {
        case BUCKET_IDLE:

            if (system_paused)
                break;

            if (stop_armed && tim4_exp)
                break;

            if (pending_bucket_requests == 0 || isEmpty(&head))
                break;

            break_hi();

            dequeue(&head, &active_object);

            if (isEmpty(&head))
                tail = NULL;

            if (active_object == NULL)
                break;

            pending_bucket_requests--;

            active_target = active_object->e.itemCode;

            active_entry = rotation_table[current_region][active_target];

            bucket_deadline = millis_now() + 150U;

            bucket_state = OBJECT_FALLING;

            break;


        case OBJECT_FALLING:
            //start timer break high (done in main) until timer expires
            //object considered to have fallen into bucket when timer expired
            if ((int32_t)(millis_now() - bucket_deadline) >= 0)
            {
                if (active_entry.steps == 50 ||
                    active_entry.steps == 100)
                {
                    if (stepper_start_scurve(
                            active_entry.dir,
                            active_entry.steps))
                    {
                        bucket_state = BUCKET_MOVING;
                    }
                }
                else
                {
                    bucket_state = BUCKET_COMPLETE;
                }
            }

            break;


        case BUCKET_MOVING:
            //checks the async done variable
            //since interrupt tim5 interrupt writes
            //and main reads -> have a shared resource
            //need to make sure accesses are atomic (interrupts are briefly disabled while this is read) 
            if (stepper_take_done())
            {
                bucket_state = BUCKET_COMPLETE;
            }

            break;


        case BUCKET_COMPLETE:

            current_region = active_target;

            if (active_target == BLACK)
                bl_count++;
            else if (active_target == ALUMINIUM)
                al_count++;
            else if (active_target == WHITE)
                wh_count++;
            else if (active_target == STEEL)
                st_count++;

            free(active_object);
            active_object = NULL;

            bucket_state = BUCKET_IDLE;

           if (!system_paused &&
                pending_bucket_requests == 0 &&
                !(stop_armed && tim4_exp))
            {
                forward();
            }
            break;
    }
}

static void do_rampdown(void)
{
    break_hi();

    cli();

    LCDClear();
    LCDWriteStringXY(0, 0, "W: B: S: A:");
    LCDWriteIntXY(0, 1, wh_count, 2);
    LCDWriteIntXY(3, 1, bl_count, 2);
    LCDWriteIntXY(6, 1, st_count, 2);
    LCDWriteIntXY(9, 1, al_count, 2);

    while (1);
}

static void pause_task(void)
{
    switch (pause_state)
    {
        case PAUSE_IDLE:

            if (pause_edge_pending)
            {
                pause_edge_pending = 0;
                pause_timer = millis_now();

                pause_state = PAUSE_DEBOUNCE_PRESS;
            }

            break;


        case PAUSE_DEBOUNCE_PRESS:

            if ((uint32_t)(millis_now() - pause_timer) >= DEBOUNCE_MS)
            {
                // Button is active-low.
                if (!(PIND & _BV(PD1)))
                {
                    // Valid press: generate exactly one pause event.
                    event_queue_push_isr(EVENT_PAUSE, 0, 0);

                    pause_state = PAUSE_WAIT_RELEASE;
                }
                else
                {
                    // The edge was caused by contact bounce.
                    pause_state = PAUSE_IDLE;

                    // Clear any pending interrupt before re-enabling.
                    EIFR = _BV(INTF1);
                    EIMSK |= _BV(INT1);
                }
            }

            break;


        case PAUSE_WAIT_RELEASE:

            // Wait until the button goes high.
            if (PIND & _BV(PD1))
            {
                pause_timer = millis_now();
                pause_state = PAUSE_DEBOUNCE_RELEASE;
            }

            break;


        case PAUSE_DEBOUNCE_RELEASE:

            // If it goes low again, release was not stable.
            if (!(PIND & _BV(PD1)))
            {
                pause_state = PAUSE_WAIT_RELEASE;
            }
            else if ((uint32_t)(millis_now() - pause_timer) >= DEBOUNCE_MS)
            {
                // Stable release: allow the next press to trigger INT1.
                pause_state = PAUSE_IDLE;

                EIFR = _BV(INTF1);
                EIMSK |= _BV(INT1);
            }

            break;


        default:
            pause_state = PAUSE_IDLE;
            break;
    }
}

static void stop_task(void)
{
    if (stop_armed &&
        tim4_exp)
    {
        do_rampdown();
    }
}
ISR(INT2_vect)
{
    reflective_interrupt_count++;  
    uint16_t minimum;
    uint16_t samples;

    if (PIND & OR)
    {
        adc_capture_begin_isr();
    }
    else
    {
        if (adc_capture_end_isr(&minimum, &samples))
        {
            event_queue_push_isr(
                EVENT_REFLECTIVE,
                minimum,
                samples
            );
        }
    }
}

ISR(INT3_vect)
{
    bucket_interrupt_count++;
    event_queue_push_isr(EVENT_BUCKET, 0, 0);
}

ISR(INT1_vect)
{
    // Disable further interrupts until the button is released.
    EIMSK &= ~_BV(INT1);

    // Notify pause_task() that a falling edge occurred.
    pause_edge_pending = 1;
}

    //event_queue_push_isr(EVENT_PAUSE, 0, 0);

ISR(INT0_vect)
{
    EIMSK &= ~_BV(INT0);
    event_queue_push_isr(EVENT_STOP, 0, 0);
}

ISR(BADISR_vect)
{
    PORTL = 0xFF; // turn all status LED on
    // trap the program here
    break_hi();
    while (1)
        ;
}

