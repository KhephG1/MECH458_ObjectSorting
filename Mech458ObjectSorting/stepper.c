/* stepper.c
 * Continuous stepper motor driver for the ATmega2560.
 *
 * - Full-step motor control through PORTA using a four-state full stepping sequence
 * - Stepper S-curve implementation based on Timer5 CTC interrupt
 * - Acceleration, indefinite cruise, and controlled deceleration profiles
 * - Continuous rotation in clockwise (CW) or counterclockwise (CCW) directions
 * - Absolute bucket position tracking with wraparound over one revolution
 * - Future-position prediction based on the current motion profile and timer state
 * - Function to check if object can be dropped based on predicted angle
 * - Homing routine using the hardware input sensor
 *
 * MECH 458, Fall 2026, Khephren Gould & Clifton Tollefson
 */

#include "stepper.h"
#include "avr/interrupt.h"
#include "avr/io.h"
#include "breadboard_io.h"
#include "myutils.h"
#include "mtimer.h"

//Defines the window (center +/- acceptance steps) for which the stepper position is considered valid
//for a given target region
#define BUCKET_ACCEPTANCE_STEPS    16U

//number of acceleration and deceleration steps
#define ACCEL_PROFILE_STEPS        20U
#define DECEL_PROFILE_STEPS        20U

//global variable to track the current step in the sequence (1,2,3,4)
uint8_t stepper_step = 1;

static volatile StepperState stepper_state = STEPPER_IDLE;

//global variables to track current step, direction, and status
static volatile uint8_t bucket_position_steps = 0;
static volatile uint8_t stepper_direction = CW;
static volatile uint8_t stepper_active = 0;
static volatile uint8_t stop_requested = 0;

//global variable to track what index should be used for accel / decel profiles
static volatile uint8_t profile_index = 0;

//Full step stepper table
const uint8_t portA_table[4] = {
    EN0_PIN | L1_PIN | EN1_PIN | L3_PIN,
    EN0_PIN | L2_PIN | EN1_PIN | L3_PIN,
    EN0_PIN | L2_PIN | EN1_PIN | L4_PIN,
    EN0_PIN | L1_PIN | EN1_PIN | L4_PIN
};

//acceleration profile in us
static const uint16_t stepper_accel_us[20] = {
    20951, 20349, 18707, 16367, 13987, 11945, 10319, 9056, 8082, 7327,
    6740, 6283, 5928, 5656, 5451, 5303, 5202, 5140, 5110, 5101
};

//cruise stage step time
static const uint16_t stepper_cruise_interval_us = 5100;

//deceleration profile (identical to acceleration profile)
static const uint16_t stepper_decel_us[20] = {
    5101, 5110, 5140, 5202, 5303, 5451, 5656, 5928, 6283, 6740,
    7327, 8082, 9056, 10319, 11945, 13987, 16367, 18707, 20349, 20951
};

//helper function to update the position of the bucket based on current direction
static inline void update_bucket_position(uint8_t dir)
{
    //clockwise, increment the position
    if (dir == CW) {
        bucket_position_steps++;
        //wrap back to zero if greater than 200
        if (bucket_position_steps >= STEPS_PER_REVOLUTION)
            bucket_position_steps = 0;
    }
    //counter clockwise, decrement the position
    else {
        //wrap back to 199 if zero (200 = 0)
        if (bucket_position_steps == 0)
            bucket_position_steps = STEPS_PER_REVOLUTION - 1U;
        else
            bucket_position_steps--;
    }
}

//figure out the next step in the profile
uint8_t stepper_state_step(uint8_t current_step, uint8_t dir)
{
    switch (current_step) {
        case 1:
            //clockwise -> 2, counter clockwise -> wrap to 4
            return (dir == CW) ? 2 : 4;

        case 2:
            return (dir == CW) ? 3 : 1;

        case 3:
            return (dir == CW) ? 4 : 2;

        case 4:
            return (dir == CW) ? 1 : 3;

        default:
            //invalid! return zero to indicate
            return 0;
    }
}


static inline void execute_step(void)
{
    stepper_step = stepper_state_step(
        stepper_step,
        stepper_direction
    );

    PORTA = portA_table[stepper_step - 1U];

    update_bucket_position(stepper_direction);
}


void stepper_init(void)
{
    uint8_t old_sreg = SREG;
    cli();

    TCCR5A = 0;
    TCCR5B = _BV(WGM52);

    TIMSK5 &= ~_BV(OCIE5A);
    TIFR5 = _BV(OCF5A);

    TCNT5 = 0;
    OCR5A = 0;

    stepper_state = STEPPER_IDLE;
    stepper_active = 0;
    stop_requested = 0;
    profile_index = 0;

    SREG = old_sreg;
}



uint8_t stepper_start_continuous(uint8_t dir)
{
    //check for invalid direction
    if (dir != CW && dir != CCW)    
        return 0;

    //enter critical section
    uint8_t old_sreg = SREG;
    cli();

    //stepper is busy! cant start it
    if (stepper_active) {
        SREG = old_sreg;
        return 0;
    }

    stepper_direction = dir;
    stepper_state = STEPPER_ACCEL;

    profile_index = 0;
    stop_requested = 0;
    stepper_active = 1;

    execute_step();

    TCNT5 = 0;
    //assign next step duration to timer5 output compare register
    OCR5A = stepper_accel_us[0] - 1U;

    TIFR5 = _BV(OCF5A);
    //enable timer 5 output compare interrupt
    TIMSK5 |= _BV(OCIE5A);

    //start the timer in CTC mode
    TCCR5B = _BV(WGM52) | _BV(CS51);

    SREG = old_sreg;

    return 1;
}


uint8_t stepper_request_stop(void)
{
    //enter critical section
    uint8_t old_sreg = SREG;
    cli();

    if (!stepper_active) {
        SREG = old_sreg;
        return 0;
    }

    stop_requested = 1;

    SREG = old_sreg;

    return 1;
}


uint8_t stepper_is_busy(void)
{
    return stepper_active;
}


StepperState stepper_get_state(void)
{
    StepperState result;
    //enter critical section
    uint8_t old_sreg = SREG;
    cli();

    result = stepper_state;
    //leave critical section
    SREG = old_sreg;

    return result;
}


void stepper_get_motion(StepperMotion *motion)
{
    if (motion == NULL)
        return;

    //enter critical section (read the interrupt status register first)
    uint8_t old_sreg = SREG;
    //clear the interrupt status register (which disables interrupts)
    cli();

    motion->position_steps = bucket_position_steps;
    motion->direction = stepper_direction;
    motion->busy = stepper_active;
    motion->state = stepper_state;
    //restore the old interrupt configuration
    SREG = old_sreg;
}


static uint8_t predict_next_interval(
    StepperState *state,
    uint8_t *index,
    uint8_t stop_req,
    uint16_t *next_interval
)
{
    //3 separate cases to handle
    //1. accelerating
    //2. cruising
    //3. decelerating
    switch (*state) {


        case STEPPER_ACCEL:
            (*index)++;

            if (stop_req) {
                *state = STEPPER_DECEL;
                //index is reversed for decel profile!
                *index = DECEL_PROFILE_STEPS - *index;
                //set next step time based on the decel profile
                *next_interval = stepper_decel_us[*index];
            }
            
            else if (*index < ACCEL_PROFILE_STEPS) {
                *next_interval = stepper_accel_us[*index];
            }
            else {
                *state = STEPPER_CRUISE;
                *next_interval = stepper_cruise_interval_us;
            }

            return 1;

        case STEPPER_CRUISE:

            if (stop_req) {
                *state = STEPPER_DECEL;
                *index = 0;
                *next_interval = stepper_decel_us[0];
            }
            else {
                *next_interval = stepper_cruise_interval_us;
            }

            return 1;


        case STEPPER_DECEL:

            (*index)++;

            if (*index < DECEL_PROFILE_STEPS) {
                *next_interval = stepper_decel_us[*index];
                return 1;
            }

            return 0;


        default:
            return 0;
    }
}

uint8_t stepper_predict_position_us(uint32_t time_ahead_us)
{
    uint8_t position;
    uint8_t direction;
    uint8_t active;
    uint8_t index;
    uint8_t stop_req;

    uint16_t timer_count;
    uint16_t timer_compare;

    uint8_t compare_pending;

    StepperState state;
    //disable interrupts before reading the global variables
    //we dont want the timer 5 interrupt to modify some of them 
    //while we have already read others from the last step
    uint8_t old_sreg = SREG;
    cli();

    position        = bucket_position_steps;
    direction       = stepper_direction;
    active          = stepper_active;
    state           = stepper_state;
    index           = profile_index;
    stop_req        = stop_requested;

    timer_count     = TCNT5;
    timer_compare   = OCR5A;
    compare_pending = (TIFR5 & _BV(OCF5A)) != 0;
    //exit critical section
    SREG = old_sreg;

    if (!active)
        return position;

    //find the time remaining in the current step 
    uint32_t time_remaining = (uint32_t)(timer_compare - timer_count) + 1U;

    //count the number of steps until that will elapse until lookahead time is reached
    while (time_remaining <= time_ahead_us) {
        //update time ahead based on the time elapsed in the current step
        time_ahead_us -= time_remaining;
        //todo: this pattern is used in multiple places maybe make it a function
        if (direction == CW) {
            position++;

            if (position >= STEPS_PER_REVOLUTION)
                position = 0;
        }
        else {
            if (position == 0)
                position = STEPS_PER_REVOLUTION - 1U;
            else
                position--;
        }

        //find the next interval time
        uint16_t next_interval;

        //update the index and next interval time
        if (!predict_next_interval(
                &state,
                &index,
                stop_req,
                &next_interval))
        {
            break;
        }

        time_remaining = next_interval;
    }
    //return the predicted step position after time_ahead_us microseconds
    return position;
}



// function to determine if the object should be dropped now based on lookahead prediction
// a valid drop window is defined (center +/- 16 steps (15 degrees))
// the function accepts the lookahead time (eg: 150ms)
// returns a boolean yes or no answer
uint8_t stepper_is_position_valid(
    ObjectType target,
    uint32_t time_ahead_us
)
{
    static const uint8_t target_positions[4] = {
        0,    /* BLACK */
        50,   /* ALUMINIUM */
        100,  /* WHITE */
        150   /* STEEL */
    };
    //invalid object !
    if (target > STEEL)
        return 0;

    uint8_t predicted_position =
        stepper_predict_position_us(time_ahead_us);

    uint8_t target_position = target_positions[target];

    uint8_t difference;

    if (predicted_position >= target_position)
        difference = predicted_position - target_position;
    else
        difference = target_position - predicted_position;

    if (difference > STEPS_PER_REVOLUTION / 2U)
        difference = STEPS_PER_REVOLUTION - difference;

    return (difference <= BUCKET_ACCEPTANCE_STEPS);
}

ISR(TIMER5_COMPA_vect)
{
    if (!stepper_active) {
        //conifgure timer in CTC mode
        TCCR5B = _BV(WGM52);
        //disable future interrupts (stepper is done)
        TIMSK5 &= ~_BV(OCIE5A);
        return;
    }
    //apply the outputs for the current step using portA table
    execute_step();

    uint16_t next_interval;

    switch (stepper_state) {

        case STEPPER_ACCEL:

            profile_index++;

            if (stop_requested) {
                //stop accelerating and start decelerating
                stepper_state = STEPPER_DECEL;

                profile_index =
                    DECEL_PROFILE_STEPS - profile_index;

                next_interval = stepper_decel_us[profile_index];
            }
            else if (profile_index < ACCEL_PROFILE_STEPS) {
                next_interval = stepper_accel_us[profile_index];
            }
            else {
                stepper_state = STEPPER_CRUISE;
                next_interval = stepper_cruise_interval_us;
            }

            OCR5A = next_interval - 1U;
            break;

        case STEPPER_CRUISE:

            if (stop_requested) {
                stepper_state = STEPPER_DECEL;
                profile_index = 0;
                next_interval = stepper_decel_us[0];
            }
            else {
                next_interval = stepper_cruise_interval_us;
            }
            //set output compare register based on next step time
            OCR5A = next_interval - 1U;
            break;


        case STEPPER_DECEL:

            profile_index++;

            if (profile_index < DECEL_PROFILE_STEPS) {
                next_interval = stepper_decel_us[profile_index];
                //set output compare register based on next step time
                OCR5A = next_interval - 1U;
            }
            else {
                //we are at the end of the decel profile -> the motor is stopped
                TCCR5B = _BV(WGM52);
                //disable future interrupts
                TIMSK5 &= ~_BV(OCIE5A);
                //stepper no longer active (accept future movement requests)
                stepper_active = 0;
                stepper_state = STEPPER_IDLE;
                stop_requested = 0;
                profile_index = 0;
            }

            break;
            
        default:
            break;
    }
}

//simple blocking non s-curve rotation called by home on black
uint8_t rotate(uint8_t dir, uint8_t steps, uint8_t current_step)
{
    while (steps > 0)
    {
        PORTA = portA_table[current_step - 1];
        current_step = stepper_state_step(current_step, dir);
        steps--;
        mTimer(15);
    } 
    return current_step;
}


int8_t home_on_black(void)
{
    //HE sensor is active low
    while ((PINF & HE) != 0) {
        stepper_step = rotate(CW, 1, stepper_step);
    }
    //reset the current step position
    bucket_position_steps = 0;
    return 0;
}
