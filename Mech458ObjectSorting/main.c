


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


#define OBJECT_TRANSFER_MS 130U
#define OBJECT_TRANSFER_US 150000UL

//FSM enums
typedef enum {
    BUCKET_IDLE,
    BUCKET_WAITING_FOR_ALIGNMENT
} BucketState;
typedef enum {
    PAUSE_IDLE,
    PAUSE_DEBOUNCE_PRESS,
    PAUSE_WAIT_RELEASE,
    PAUSE_DEBOUNCE_RELEASE
} PauseState;

// global variable holds current state of system
static uint8_t system_paused = 0;
static uint8_t stop_armed = 0;
static uint8_t task_fault = 0;
//pause fsm
static PauseState pause_state = PAUSE_IDLE;
static volatile uint8_t pause_edge_pending = 0;
static uint32_t pause_timer = 0;
//bucket fsm
static BucketState bucket_state = BUCKET_IDLE;
static link *bucket_candidate = NULL;
static link *bucket_in_transit = NULL;
static uint32_t transfer_start_ms = 0;
static uint8_t transfer_active = 0;
static uint8_t stop_on_next = 0;
//object queue
link *head;
link *tail;
//measurement queue
static link *measurement_head;
static link *measurement_tail;
// block count variables
static uint8_t wh_count = 0;
static uint8_t bl_count = 0;
static uint8_t al_count = 0;
static uint8_t st_count = 0;
//scheduler variables
static uint8_t pending_bucket_requests = 0;
static uint8_t pending_pause_events = 0;
static uint8_t stop_request_pending = 0;
//debugging
volatile uint8_t reflective_interrupt_count = 0;
volatile uint8_t bucket_interrupt_count = 0;
//function declarations
static void reflective_task(void);
static void control_task(void);
static void stop_task(void);
static void reflective_task(void);
static void event_task(void);
static void bucket_task(void);
static void pause_task(void);




static uint8_t bucket_choose_direction(ObjectType target)
{
    static const uint8_t target_positions[4] = {
        0, 50, 100, 150
    };

    StepperMotion motion;
    stepper_get_motion(&motion);

    uint8_t target_position = target_positions[target];

    //see the brainstorming notes / our original way of determining rotation direction
    //we cant use the lookup table anymore since rotation angles are continuous not 50 100 150 etc
    int16_t diff = (int16_t)target_position - (int16_t)motion.position_steps;
    if (diff < 0) {
        diff += STEPS_PER_REVOLUTION;
    }

    uint8_t cw_distance  = (uint8_t)diff;
    uint8_t ccw_distance = (diff == 0) ? 0U : (STEPS_PER_REVOLUTION - (uint8_t)diff);

    return (cw_distance <= ccw_distance) ? CW : CCW;
}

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
        control_task();
        bucket_task();
        reflective_task();
        pause_task();
        stop_task();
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
            break_hi();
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
        else if (minimum < 956)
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
            stepper_request_stop();
             uint8_t length = size(&head, &tail);
            LCDClear();
            LCDWriteStringXY(0,0,"W: B: S: A: U:");
            LCDWriteIntXY(0,1,wh_count,2);
            LCDWriteIntXY(3,1,bl_count,2);
            LCDWriteIntXY(6,1,st_count,2);
            LCDWriteIntXY(9,1,al_count,2);
            LCDWriteIntXY(12,1,length,2);
        }
        else if (bucket_candidate == NULL &&
         pending_bucket_requests == 0)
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
    /*
     * 1. Complete the previous object transfer.
     */
    if (transfer_active &&
        (uint32_t)(millis_now() - transfer_start_ms)
            >= OBJECT_TRANSFER_MS)
    {
        ObjectType completed_type =
            bucket_in_transit->e.itemCode;

        if (completed_type == BLACK)
            bl_count++;
        else if (completed_type == ALUMINIUM)
            al_count++;
        else if (completed_type == WHITE)
            wh_count++;
        else if (completed_type == STEEL)
            st_count++;

        free(bucket_in_transit);
        bucket_in_transit = NULL;

        transfer_active = 0;
    }
    //queue empty, and stepper moving? stop the stepper
    StepperMotion mot;
    stepper_get_motion(&mot)
    if(mot.busy && isEmpty(&head)){
        stepper_request_stop();

    //we have a valid object, wait for stepper to align
    }else if (bucket_candidate == NULL &&
        pending_bucket_requests > 0)
    {
        dequeue(&head, &bucket_candidate);

        if (isEmpty(&head))
            tail = NULL;

        if (bucket_candidate != NULL)
        {
            pending_bucket_requests--;

            bucket_state = BUCKET_WAITING_FOR_ALIGNMENT;
        }
        
        if(!isEmpty(&head) && (firstValue(&head).itemCode ==  bucket_candidate->e.itemCode )){
            stop_on_next = 1;
        }else if(stop_on_next){
            stepper_request_stop();
            stop_on_next = 0;
        }
    }

    //handles pause and rampdown cases
    if (system_paused || (stop_armed && tim4_exp))
    {
        break_hi();
        return;
    }

    if (bucket_state == BUCKET_WAITING_FOR_ALIGNMENT)
    {
        //immediately check if the current position is already valid to drop
        if (stepper_is_position_valid(
                bucket_candidate->e.itemCode,
                OBJECT_TRANSFER_US))
        {
            //no matter how fast the belt is going should
            //enforce that at least lookahead time has elapsed between object drops. 
            //the stepper fsm relies on this
            if (transfer_active)
                return;
            
            //if the current position is valid, drop the object
            forward();

            //assign the previousl dropped object to the current one
            bucket_in_transit = bucket_candidate;
            bucket_candidate = NULL;
            //start the lookahead timer
            transfer_start_ms = millis_now();
            transfer_active = 1;
            //reset the bucket fsm
            bucket_state = BUCKET_IDLE;
        }
        else
        {
            //need to keep rotating
            StepperMotion motion;
            stepper_get_motion(&motion);

            //based on the current object should we change directions
            uint8_t desired_dir =
                bucket_choose_direction(
                    bucket_candidate->e.itemCode
                );
            //is the stepper not rotating? if not start rotating now
            if (!motion.busy)
            {
                stepper_start_continuous(desired_dir);
            }
            //otherwise tell the stepper to stop if we need a direction change
            else if (motion.direction != desired_dir)
            {
                stepper_request_stop();
            }
        }
      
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

