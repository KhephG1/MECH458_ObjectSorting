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

//     for (;;) {
//         uint8_t ev;
//         //prevent the race condition
//         //ev grabs pending events
//         //interrupt fires which modifies pending events
//         //pending events immediately cleared losing the flag
//         cli();
//         ev = pending_events;
//         pending_events = 0; 
//         sei();
        
//         if (tim4_exp)      { do_rampdown();}
//         if (ev & EV_PAUSE)     { toggle_pause(); }

//         // priority = physical order on the belt
//         if (ev & EV_REFLECTIVE) {do_reflective_stage();}
//         if (ev & EV_BUCKET)     {do_bucket_stage();}
//     }
// }

// void do_reflective_stage(){
//     LCDClear();

//     // variable to store lowest val seen by ADC
//     uint16_t min_Reading = 1023;
//     uint16_t sample_count = 0;
//     // while an object is infront of sensor
//     while ((PIND & OR) != 0)
//     {
//         uint16_t result = read_adc();
//         if (result < min_Reading)
//         {
//             min_Reading = result;
//             sample_count++;
//         }
//     }
//     //return if no samples taken
//     if(sample_count == 0){
//         return;
//     }
    
//     link *NewLink;
//     initLink(&NewLink);

//     // Display min_Reading
//     // LCDWriteStringXY(0, 0, "CODE:");
//     // LCDWriteIntXY(7, 0, min_Reading, 4);
//     LCDWriteStringXY(0,0,"INT");
//     LCDWriteIntXY(7, 0, reflective_interrupt_count, 4);

//     if (min_Reading < 283)
//     {
//         // found aluminum!
//         NewLink->e.itemCode = ALUMINIUM;
//         LCDWriteStringXY(0, 1, "ALUMINUM");
//     }
//     else if (min_Reading < 727)
//     {
//         // found steel!
//         NewLink->e.itemCode = STEEL;
//         LCDWriteStringXY(0, 1, "STEEL");
//     }
//     else if (min_Reading < 955)
//     {
//         // found white!
//         NewLink->e.itemCode = WHITE;
//         LCDWriteStringXY(0, 1, "WHITE");
//     }
//     else
//     {
//         NewLink->e.itemCode = BLACK;
//         LCDWriteStringXY(0, 1, "BLACK");
//     }

//     enqueue(&head, &tail, &NewLink);

// }


// void do_bucket_stage(){
//     // an object has hit the EX sensor: stop the belt
//     break_hi();
//     link *current_object = NULL;
//     dequeue(&head, &current_object);
//     // if we just emptied the list be sure to reset tail!
//     if (isEmpty(&head))
//     {
//         tail = NULL;
//     }
//     // if this function is called but no elements are in the list,
//     // go back to polling stage
//     if (current_object == NULL)
//     {
//         forward();
//         return;
//     }

//     // LCDWriteInt(current_object->e.itemCode, 1);
//     ObjectType target = current_object->e.itemCode;

//     // to rotate
//     table_entry entry = rotation_table[current_region][target];
//     if (entry.steps == 50)
//     {
//         stepper_step = s_curve_50(entry.dir, stepper_step);
//     }
//     else if (entry.steps == 100)
//     {
//         stepper_step = s_curve_100(entry.dir, stepper_step);
//     }
//     // update the current region to the one we just rotated to
//     current_region = target;
//     LCDWriteIntXY(9, 1, current_region, 3);
//     forward();
	
// 	if(target == 0){
// 		bl_count++;
// 	}else if(target == 1){
// 		al_count++;
// 	}else if(target == 2){
// 		wh_count++;
// 	}else if(target == 3){
// 		st_count++;
// 	}
//     // make sure to free the memory for the link
//     free(current_object);
//     //todo figure out why two blocks are being read and how to fix it
// }


// void toggle_pause(){
//     if(paused_flag == 0){
//         break_hi();
//         uint8_t length = size(&head, &tail);
//         LCDClear();
//         LCDWriteStringXY(0,0,"W: B: S: A: U:");
//         LCDWriteIntXY(0,1,wh_count,2);
//         LCDWriteIntXY(3,1,bl_count,2);
//         LCDWriteIntXY(6,1,st_count,2);
//         LCDWriteIntXY(9,1,al_count,2);
//         LCDWriteIntXY(12,1,length,2);
//         paused_flag = 1;
//     }else{
//         forward();
//         LCDClear();
//         paused_flag = 0;
//     }
// }

// void do_rampdown(){
//     break_hi();
//     cli();
//     LCDClear();
//     LCDWriteStringXY(0,0,"W: B: S: A:");
//     LCDWriteIntXY(0,1,wh_count,2);
//     LCDWriteIntXY(3,1,bl_count,2);
//     LCDWriteIntXY(6,1,st_count,2);
//     LCDWriteIntXY(9,1,al_count,2);
//     while (1);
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


