/* stepper.h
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
#ifndef STEPPER_H
#define STEPPER_H

#include <stdint.h>
#include "linkedqueue.h"

#define CW  0
#define CCW 1

#define STEPS_PER_REVOLUTION       200U

typedef enum {
    STEPPER_IDLE,
    STEPPER_ACCEL,
    STEPPER_CRUISE,
    STEPPER_DECEL
} StepperState;

typedef struct {
    uint8_t position_steps;
    uint8_t direction;
    uint8_t busy;
    StepperState state;
} StepperMotion;

/**
 * @brief Initializes the stepper motor driver and Timer5.
 *
 * Configures Timer5 for CTC operation with a 1 MHz timer clock.
 * Disables the compare-match interrupt and resets the driver state
 * to STEPPER_IDLE.
 *
 */
void stepper_init(void);

/**
 * @brief Starts continuous stepper motor rotation.
 *
 * Begins motor rotation in the specified direction using the
 * configured acceleration profile, followed by indefinite
 * operation at the cruise speed.
 *
 * @param dir Direction of rotation (CW or CCW).
 *
 * @return 1 if the motor successfully starts, or 0 if the direction
 *         is invalid or the motor is already running.
 *
 * @note The first motor step is executed immediately.
 */
uint8_t stepper_start_continuous(uint8_t dir);

/**
 * @brief Requests the stepper motor to stop.
 *
 * Sets the stop-request flag, causing the motor to transition
 * from its current motion profile into the deceleration profile.
 *
 * @return 1 if a stop request is accepted, or 0 if the motor
 *         is not currently running.
 *
 * @note The motor does not stop immediately. Deceleration is
 *       performed by the Timer5 compare-match ISR.
 */
uint8_t stepper_request_stop(void);

/**
 * @brief Checks whether the stepper motor is currently running.
 *
 * @return 1 if the motor is active, or 0 if it is idle.
 */
uint8_t stepper_is_busy(void);

/**
 * @brief Retrieves the current stepper motor state.
 *
 * Returns the current motion state of the motor.
 *
 * @return Current StepperState (STEPPER_IDLE, STEPPER_ACCEL,
 *         STEPPER_CRUISE, or STEPPER_DECEL).
 *
 * @note Critical Section while reading the state
 *       to ensure access is atomic.
 */
StepperState stepper_get_state(void);

/**
 * @brief Retrieves the current stepper motion.
 *
 * Copies the current bucket position, rotation direction, activity
 * status, and motion state into the supplied StepperMotion structure.
 *
 * @param motion Pointer to the StepperMotion structure to populate.
 *
 * @note If motion is NULL, the function returns without modifying anything.
 * @note Contains a critical section to ensure atomic access of motion variables.
 */
void stepper_get_motion(StepperMotion *motion);

/**
 * @brief Predicts the bucket position at a future time. This is the core function
 * that enables lookahead
 *
 * Simulates the remaining motor steps over the specified lookahead
 * interval using the current timer state, rotation direction, and
 * acceleration/deceleration profile.
 *
 * @param time_ahead_us Prediction interval in microseconds.
 *
 * @return Predicted bucket position in steps, wrapping around
 *         at STEPS_PER_REVOLUTION.
 *
 * @note If the stepper is idle, the current bucket position is returned.
 */
uint8_t stepper_predict_position_us(uint32_t time_ahead_us);

/**
 * @brief Determines whether the predicted bucket position is valid
 *        for dropping an object.
 *
 * Predicts the bucket position at the specified lookahead time (using stepper predict_US) and
 * compares it against the target position associated with the object
 * type. A position is considered valid when it falls within the
 * configured acceptance window of the target.
 *
 * @param target ObjectType corresponding to the desired bucket position.
 * @param time_ahead_us Prediction interval in microseconds.
 *
 * @return 1 if the predicted position is within the acceptance window,
 *         or 0 otherwise.
 *
 * @note The target positions are defined as:
 *       BLACK = 0, ALUMINIUM = 50, WHITE = 100, STEEL = 150.
 * @note The acceptance window is BUCKET_ACCEPTANCE_STEPS on either
 *       side of the target position, accounting for wraparound after 200 steps.
 */
uint8_t stepper_is_position_valid(
    ObjectType target,
    uint32_t time_ahead_us
);

/**
 * @brief Calculates the next stepper motor sequence state.
 *
 * Determines the next full-step state based on the current step
 * and the specified direction of rotation.
 *
 * @param current_step Current stepping state (1–4).
 * @param dir Direction of rotation (CW or CCW).
 *
 * @return Next state. Returns 1 if current_step
 *         is outside the valid range.
 */
uint8_t stepper_state_step(uint8_t current_step, uint8_t dir);

/**
 * @brief Homes the bucket position using the black-region sensor.
 *
 * Continuously rotates the stepper motor clockwise until the
 * hardware sensor input indicates the black reference position.
 * Resets the tracked bucket position to zero and sets the current
 * region to BLACK.
 *
 * @return 0 when the homing operation completes.
 *
 */
int8_t home_on_black(void);

#endif
