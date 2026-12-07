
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

/* Initialization */
void stepper_async_init(void);

/* Continuous motion */
uint8_t stepper_start_continuous(uint8_t dir);
uint8_t stepper_request_stop(void);

/* Motion information */
uint8_t stepper_is_busy(void);
StepperState stepper_get_state(void);
void stepper_get_motion(StepperMotion *motion);

/* Position prediction */
uint8_t stepper_predict_position_us(uint32_t time_ahead_us);

uint8_t stepper_is_position_valid(
    ObjectType target,
    uint32_t time_ahead_us
);

/* Motor sequencing */
uint8_t stepper_state_step(uint8_t current_step, uint8_t dir);

/* Homing */
int8_t home_on_black(void);

#endif
