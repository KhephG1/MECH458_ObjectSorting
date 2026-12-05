// #include "adc.h"
// #include "breadboard_io.h"
// #include "dcmotor.h"
// #include "lcd.h"
// #include "linkedqueue.h"
// #include "mtimer.h"
// #include "myutils.h"
// #include "stepper.h"
// #include <avr/interrupt.h>
// #include <avr/io.h>
// #include <stdlib.h>


// #define EV_REFLECTIVE _BV(0)
// #define EV_BUCKET     _BV(1)
// #define EV_PAUSE      _BV(2)
// #define EV_STOP       _BV(3)


// // global variable holds current state of system
// volatile uint8_t pending_events = 0;
// volatile uint8_t paused_flag = 1;


// //debugging
// volatile uint8_t reflective_interrupt_count = 0;
// volatile uint8_t bucket_interrupt_count = 0;

// link *head;
// link *tail;

// static uint8_t wh_count, bl_count, al_count, st_count;

// void do_bucket_stage();
// void do_reflective_stage();
// void do_rampdown();
// void toggle_pause();

// int main(int argc, char *argv[])
// {

//     CLKPR = 0x80;
//     CLKPR = 0x01;

//     setup(&head, &tail);

//     cli();
//     init_breadboard_io();
//     init_dcmotor(DUTY_PERCENT, PRESCALER_3kHZ);
//     // initialize adc
//     init_adc(ONE_SHOT, AVCC, ADC_IRQ_ENABLE, ADC_10_BITS);
//     // Initialize LCD module
//     InitLCD(LS_BLINK | LS_ULINE);
//     LCDClear();
//     LCDWriteStringXY(0,0,"L Button");
//     LCDWriteStringXY(0,1,"to Start!")
//     // wait for start button
//     sei(); // Note this sets the Global Enable for all interrupts
//     // home the bucket
//     while ((PIND & 0x2) != 0)
//         ;
//     LCDClear();
//     LCDWriteStringXY(0,0,"Started: Homing");
//     uTimer(50000);
//     while ((PIND & 0x2) == 0)
//         ;
//     uTimer(50000);

//     EICRA |= _BV(ISC01) | _BV(ISC00);
//     EIMSK |= _BV(INT0);

//     EICRA |= _BV(ISC11);
//     EIMSK |= _BV(INT1);

//     EICRA |= _BV(ISC21) | _BV(ISC20);
//     EIMSK |= _BV(INT2);

//     EICRA |= _BV(ISC31);
//     EIMSK |= _BV(INT3);

//     home_on_black();
//     // start the belt
//     forward();
//     ObjectType sequence[] = {
//         ALUMINIUM,
//         STEEL,
//         WHITE,
//         BLACK,
//         WHITE,
//         STEEL,
//         ALUMINIUM,
//         BLACK
//     };

//     uint8_t i = 0;

//     for (;;)
//     {
//         ObjectType target = sequence[i];

//         table_entry entry = rotation_table[current_region][target];

//         if (entry.steps == 50)
//             stepper_step = s_curve_50(entry.dir, stepper_step);
//         else if (entry.steps == 100)
//             stepper_step = s_curve_100(entry.dir, stepper_step);

//         current_region = target;

//         i = (i + 1) % (sizeof(sequence) / sizeof(sequence[0]));
//     }
// }



// ISR(INT0_vect) {
//     uTimer(20000);
//     while((PIND & 0x01) == 1);
//     uTimer(20000);
//     LCDClear();
//     LCDWriteStringXY(0,0,"Stop in 5s");
//     mstartTimerOneShot(5000);
// }

// ISR(INT1_vect) {
//     uTimer(20000);
//     while((PIND & 0x02) == 0);
//     uTimer(20000);
//     pending_events |= EV_PAUSE;
// }



// ISR(INT2_vect) { 
//     pending_events |= EV_REFLECTIVE; 
//     reflective_interrupt_count++;
// }

// ISR(INT3_vect) { 
//     pending_events |= EV_BUCKET; 
//     bucket_interrupt_count++;
// }

// ISR(BADISR_vect)
// {
//     PORTL = 0xFF; // turn all status LED on
//     // trap the program here
//     while (1)
//         ;
// }