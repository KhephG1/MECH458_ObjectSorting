
/* stepper.c
 * Continuous stepper driver for the ATmega2560.
 *
 * - Full stepping through PORTA
 * - Timer5 CTC, 1 MHz timer clock
 * - Acceleration -> indefinite cruise -> deceleration
 * - Absolute bucket position tracking
 * - Future-position prediction
 *
 * MECH 458, Fall 2026
 */

#include "stepper.h"
#include "avr/interrupt.h"
#include "avr/io.h"
#include "breadboard_io.h"
#include "myutils.h"
#include "mtimer.h"

#define STEPS_PER_REVOLUTION       200U
#define BUCKET_ACCEPTANCE_STEPS    16U

#define ACCEL_PROFILE_STEPS        20U
#define DECEL_PROFILE_STEPS        20U

/* ---------------------------------------------------------
 * Driver state
 * --------------------------------------------------------- */

uint8_t stepper_step = 1;
ObjectType current_region = BLACK;

static volatile StepperState stepper_state = STEPPER_IDLE;

static volatile uint8_t bucket_position_steps = 0;
static volatile uint8_t stepper_direction = CW;

static volatile uint8_t stepper_active = 0;
static volatile uint8_t stop_requested = 0;

/*
 * Index of the next profile interval to execute.
 *
 * During ACCEL:
 *   profile_index identifies the next acceleration interval.
 *
 * During DECEL:
 *   profile_index identifies the next deceleration interval.
 */
static volatile uint8_t profile_index = 0;

/* ---------------------------------------------------------
 * Motor phase sequence
 * --------------------------------------------------------- */

const uint8_t portA_table[4] = {
    EN0_PIN | L1_PIN | EN1_PIN | L3_PIN,
    EN0_PIN | L2_PIN | EN1_PIN | L3_PIN,
    EN0_PIN | L2_PIN | EN1_PIN | L4_PIN,
    EN0_PIN | L1_PIN | EN1_PIN | L4_PIN
};

/* ---------------------------------------------------------
 * Generated motion profiles
 * --------------------------------------------------------- */

static const uint16_t stepper_accel_us[ACCEL_PROFILE_STEPS] = {
    20965, 20533, 19298, 17397, 15292,
    13347, 11709, 10388, 9339, 8511,
    7859, 7346, 6945, 6635, 6402,
    6232, 6117, 6046, 6011, 6001
};

static const uint16_t stepper_decel_us[DECEL_PROFILE_STEPS] = {
    6001, 6011, 6046, 6117, 6232,
    6402, 6635, 6945, 7346, 7859,
    8511, 9339, 10388, 11709, 13347,
    15292, 17397, 19298, 20533, 20965
};

static const uint16_t stepper_cruise_interval_us = 6000U;

/* ---------------------------------------------------------
 * Position and motor sequencing
 * --------------------------------------------------------- */

static inline void update_bucket_position(uint8_t dir)
{
    if (dir == CW) {
        bucket_position_steps++;

        if (bucket_position_steps >= STEPS_PER_REVOLUTION)
            bucket_position_steps = 0;
    }
    else {
        if (bucket_position_steps == 0)
            bucket_position_steps = STEPS_PER_REVOLUTION - 1U;
        else
            bucket_position_steps--;
    }
}


uint8_t stepper_state_step(uint8_t current_step, uint8_t dir)
{
    switch (current_step) {
        case 1:
            return (dir == CW) ? 2 : 4;

        case 2:
            return (dir == CW) ? 3 : 1;

        case 3:
            return (dir == CW) ? 4 : 2;

        case 4:
            return (dir == CW) ? 1 : 3;

        default:
            return 1;
    }
}


/*
 * Execute one physical motor step.
 *
 * Called once at startup and subsequently by the Timer5 ISR.
 */
static inline void execute_step(void)
{
    stepper_step = stepper_state_step(
        stepper_step,
        stepper_direction
    );

    PORTA = portA_table[stepper_step - 1U];

    update_bucket_position(stepper_direction);
}


/* ---------------------------------------------------------
 * Timer configuration
 * --------------------------------------------------------- */

void stepper_async_init(void)
{
    uint8_t old_sreg = SREG;
    cli();

    /* Timer5 CTC mode, stopped. */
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


/* ---------------------------------------------------------
 * Continuous motion control
 * --------------------------------------------------------- */

uint8_t stepper_start_continuous(uint8_t dir)
{
    if (dir != CW && dir != CCW)
        return 0;

    uint8_t old_sreg = SREG;
    cli();

    if (stepper_active) {
        SREG = old_sreg;
        return 0;
    }

    stepper_direction = dir;
    stepper_state = STEPPER_ACCEL;

    profile_index = 0;
    stop_requested = 0;
    stepper_active = 1;

    /*
     * First step is immediate.
     * The first acceleration interval determines the
     * time until the second step.
     */
    execute_step();

    TCNT5 = 0;
    OCR5A = stepper_accel_us[0] - 1U;

    TIFR5 = _BV(OCF5A);
    TIMSK5 |= _BV(OCIE5A);

    /* CTC mode, prescaler 8: 1 MHz timer clock. */
    TCCR5B = _BV(WGM52) | _BV(CS51);

    SREG = old_sreg;

    return 1;
}


/*
 * Request a controlled stop.
 *
 * The currently scheduled step is allowed to occur.
 * Deceleration begins after that step, or after acceleration
 * completes if the request was made during acceleration.
 */
uint8_t stepper_request_stop(void)
{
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


/* ---------------------------------------------------------
 * Motion state access
 * --------------------------------------------------------- */

uint8_t stepper_is_busy(void)
{
    return stepper_active;
}


StepperState stepper_get_state(void)
{
    StepperState result;

    uint8_t old_sreg = SREG;
    cli();

    result = stepper_state;

    SREG = old_sreg;

    return result;
}


void stepper_get_motion(StepperMotion *motion)
{
    if (motion == NULL)
        return;

    uint8_t old_sreg = SREG;
    cli();

    motion->position_steps = bucket_position_steps;
    motion->direction = stepper_direction;
    motion->busy = stepper_active;
    motion->state = stepper_state;

    SREG = old_sreg;
}


/* ---------------------------------------------------------
 * Internal trajectory prediction helper
 * --------------------------------------------------------- */

/*
 * Simulate the state transition immediately following a
 * predicted step.
 *
 * Returns:
 *   1 = another step is scheduled
 *   0 = motor stops after this step
 *
 * The same transition rules are used by the real ISR.
 */
static uint8_t predict_next_interval(
    StepperState *state,
    uint8_t *index,
    uint8_t stop_req,
    uint16_t *next_interval
)
{
    switch (*state) {


        case STEPPER_ACCEL:

            (*index)++;

            if (stop_req) {
                /* Abort acceleration and begin deceleration. */
                *state = STEPPER_DECEL;

                *index = DECEL_PROFILE_STEPS - *index;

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


/* ---------------------------------------------------------
 * Future position prediction
 * --------------------------------------------------------- */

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

    /*
     * Take an atomic snapshot of the motion and timer state.
     */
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

    SREG = old_sreg;

    if (!active)
        return position;

    /*
     * Time until the next physical step.
     */
    uint32_t time_remaining;

    if (compare_pending) {
        time_remaining = 0;
    }
    else {
        time_remaining =
            (uint32_t)(timer_compare - timer_count) + 1U;
    }

    /*
     * Simulate all step events inside the prediction window.
     */
    while (time_remaining <= time_ahead_us) {

        time_ahead_us -= time_remaining;

        /* Predict the physical step. */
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

        uint16_t next_interval;

        /*
         * Determine the interval following this predicted step.
         */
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

    /* Shortest circular distance. */
    if (difference > STEPS_PER_REVOLUTION / 2U)
        difference = STEPS_PER_REVOLUTION - difference;

    return (difference <= BUCKET_ACCEPTANCE_STEPS);
}


/* ---------------------------------------------------------
 * Timer5 interrupt
 * --------------------------------------------------------- */

ISR(TIMER5_COMPA_vect)
{
    if (!stepper_active) {
        TCCR5B = _BV(WGM52);
        TIMSK5 &= ~_BV(OCIE5A);
        return;
    }

    /*
     * The timer event represents the next physical step.
     */
    execute_step();

    uint16_t next_interval;

    switch (stepper_state) {

        case STEPPER_ACCEL:

            profile_index++;

            if (stop_requested) {
                /* Abort acceleration and begin deceleration. */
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

            OCR5A = next_interval - 1U;
            break;


        case STEPPER_DECEL:

            profile_index++;

            if (profile_index < DECEL_PROFILE_STEPS) {
                next_interval = stepper_decel_us[profile_index];
                OCR5A = next_interval - 1U;
            }
            else {
                /* Deceleration has completed. */
                TCCR5B = _BV(WGM52);
                TIMSK5 &= ~_BV(OCIE5A);

                stepper_active = 0;
                stepper_state = STEPPER_IDLE;
                stop_requested = 0;
                profile_index = 0;
            }

            break;


        default:

            TCCR5B = _BV(WGM52);
            TIMSK5 &= ~_BV(OCIE5A);

            stepper_active = 0;
            stepper_state = STEPPER_IDLE;
            stop_requested = 0;

            break;
    }
}


/* ---------------------------------------------------------
 * Homing
 * --------------------------------------------------------- */
uint8_t rotate(uint8_t dir, uint8_t steps, uint8_t current_step)
{
    while (steps > 0)
    {
        PORTA = portA_table[current_step - 1];
        current_step = stepper_state_step(current_step, dir);
        steps--;
        mTimer(15);
    } // while
    return current_step;
} // rotate

int8_t home_on_black(void)
{
    while ((PINF & HE) != 0) {
        stepper_step = rotate(CW, 1, stepper_step);
    }

    uint8_t old_sreg = SREG;
    cli();

    bucket_position_steps = 0;
    current_region = BLACK;

    SREG = old_sreg;

    return 0;
}
