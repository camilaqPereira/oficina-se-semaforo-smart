#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/timer.h"

/* --------- GPIO --------- */
#define RED_LED_PIN 11          // Pin for red LED
#define GREEN_LED_PIN 13        // Pin for green LED
#define YELLOW_LED_PIN 12       // Pin for yellow LED
#define BUTTONA_PIN 5           // Pin for button A - mode switch
#define BUTTONB_PIN 6           // Pin for button B - emergency mode

#define RED_DELAY_US 7000000         // Duration for red light
#define GREEN_DELAY_US 10000000      // Duration for green light
#define YELLOW_DELAY_US 3000000      // Duration for yellow light
#define EMERGENCY_DELAY_US 15000000  // Duration for emergency mode
#define NOCTURNAL_DELAY_US 1500000   // Duration for nocturnal mode
#define DEBOUNCE_TIME 200            // Debounce time in milliseconds


const uint LED_MASK = (1 << RED_LED_PIN) | (1 << GREEN_LED_PIN) | (1 << YELLOW_LED_PIN);  // Bitmask for LEDs

/*
 * Enumeration for the semaphore states
 */

typedef enum {
    RED,
    GREEN,
    YELLOW,
    YELLOW_EMERGENCY,
    YELLOW_NOCTURNAL,
    OFF
} semaphore_state_t;


/* -------------- Flags --------------*/
volatile bool normal_mode_on = true;        // Flag to indicate if normal mode is on
volatile bool emergency_mode_on = false;    // Flag to indicate if emergency mode is on
volatile bool switch_mode = false;          // Flag to indicate if the mode switch is requested

volatile semaphore_state_t current_state = RED;  // Current state of the semaphore. Initial state is RED

/* -------- Function prototypes -------- */
int64_t semaphore_alarm_callback(alarm_id_t id, void *user_data);
void stop_alarms(alarm_id_t id);
void gpio_irq_handler(uint gpio, uint32_t events);


int main()
{

    /* ------------------ Initialization of peripherals ------------------ */
    stdio_init_all();

    // Set up GPIO pins for LEDs and buttons
    gpio_init_mask(LED_MASK | (1 << BUTTONA_PIN) | (1 << BUTTONB_PIN));
    gpio_set_dir_masked(LED_MASK | (1 << BUTTONA_PIN) | (1 << BUTTONB_PIN), LED_MASK);

    // Set pull-up resistors for buttons
    gpio_pull_up(BUTTONA_PIN);
    gpio_pull_up(BUTTONB_PIN);

    /* -------------- Interrupt configuration ------------*/
    gpio_set_irq_enabled_with_callback(BUTTONA_PIN, GPIO_IRQ_EDGE_FALL, true, &gpio_irq_handler);
    gpio_set_irq_enabled(BUTTONB_PIN, GPIO_IRQ_EDGE_FALL, true);

    /* -------------- Timer configuration ------------*/
    gpio_put(RED_LED_PIN, true);  // Start with red LED on
    
    alarm_id_t semaphore_alarm_id;      // Timer for semaphore state changes
    semaphore_alarm_id = add_alarm_in_us(RED_DELAY_US, &semaphore_alarm_callback, NULL, true);
    

    /* --------- Main loop --------- */
    while (true) {

       if(emergency_mode_on){
            emergency_mode_on = false;          // Reset emergency mode flag
            current_state = YELLOW_EMERGENCY;   // Set state to emergency

            stop_alarms(semaphore_alarm_id);    // Stop the semaphore timer

            gpio_put_masked(LED_MASK, (1 << YELLOW_LED_PIN));  // Turn on the yellow LED
            
            semaphore_alarm_id = add_alarm_in_us(YELLOW_DELAY_US, &semaphore_alarm_callback, NULL, true);   // Restart the timer for emergency mode
            printf("Emergency mode activated!\n");
            
        }
       
       if(switch_mode) {
            switch_mode = false;               // Reset switch mode flag
            normal_mode_on = !normal_mode_on;  // Toggle normal mode
            
            stop_alarms(semaphore_alarm_id);   // Stop the semaphore timer
            
            if(normal_mode_on) {
                current_state = RED;                            // Start normal mode with RED state
                gpio_put_masked(LED_MASK, (1 << RED_LED_PIN));  // Turn on the red LED
                semaphore_alarm_id = add_alarm_in_us(RED_DELAY_US, &semaphore_alarm_callback, NULL, true);  // Restart the timer for normal mode

                printf("Normal mode activated!\n");

            } else {
                current_state = YELLOW_NOCTURNAL;                  // Set state to nocturnal
                gpio_put_masked(LED_MASK, (1 << YELLOW_LED_PIN));  // Turn on the yellow LED
                semaphore_alarm_id = add_alarm_in_us(NOCTURNAL_DELAY_US, &semaphore_alarm_callback, NULL, true); // Restart the timer for nocturnal mode
                printf("Nocturnal mode activated!\n");
            }
        }
        sleep_ms(100);  
        
    }
}

/**
 * @brief Callback function triggered by a semaphore alarm.
 *
 * This function is called when the alarm associated with a semaphore expires.
 * It is used to update the state of a semaphore,
 * toggle LEDs, or handle timing events in the traffic light system.
 *
 * @param id The unique identifier of the triggered alarm.
 * @param user_data Pointer to user-defined data passed to the callback.
 * @return int64_t The return value determines the next alarm trigger time in microseconds.
 *                 Return 0 to cancel the alarm, or a positive value to reschedule.
 */

int64_t semaphore_alarm_callback(alarm_id_t id, void *user_data) {
    int64_t new_delay = 0;
    uint pin_on = 0;
    
    switch (current_state) {
        case RED:
            pin_on = GREEN_LED_PIN;
            current_state = GREEN;
            new_delay = GREEN_DELAY_US;
            break;
        case GREEN:
            pin_on = YELLOW_LED_PIN;
            current_state = YELLOW;
            new_delay = YELLOW_DELAY_US;
            break;
        case YELLOW:
        case YELLOW_EMERGENCY:
            pin_on = RED_LED_PIN;
            new_delay = (current_state == YELLOW_EMERGENCY) ? EMERGENCY_DELAY_US : RED_DELAY_US;
            current_state = RED;
            break;
        case YELLOW_NOCTURNAL:
            gpio_put_masked(LED_MASK, 0);
            current_state = OFF;
            new_delay = 1000000;
            break;
        default:
            pin_on = YELLOW_LED_PIN;
            current_state = YELLOW_NOCTURNAL;
            new_delay = NOCTURNAL_DELAY_US;  
            break;  
    }

    gpio_put_masked(LED_MASK, (current_state == OFF) ? 0 : (1 << pin_on));
    return new_delay;
}

/**
 * @brief Interrupt handler for GPIO events.
 *
 * This function is called when a GPIO interrupt occurs, such as a button press.
 * It handles debouncing and sets flags for mode switching or emergency mode activation.
 *
 * @param gpio The GPIO pin number that triggered the interrupt.
 * @param events The events associated with the interrupt.
 */
void gpio_irq_handler(uint gpio, uint32_t events) {
    static uint32_t buttona_last_time = 0;
    static uint32_t buttonb_last_time = 0;

    uint32_t now = us_to_ms(get_absolute_time());

    if (gpio == BUTTONA_PIN && (now - buttona_last_time > DEBOUNCE_TIME)) {
        buttona_last_time = now;
        switch_mode = true;  // Set switch mode flag 

    } else if (gpio == BUTTONB_PIN && (now - buttonb_last_time > DEBOUNCE_TIME)) {
        buttonb_last_time = now;
        if(normal_mode_on) emergency_mode_on = true;
    }
}

/**
 * @brief Stops the specified alarm.
 *
 * This function cancels the alarm with the given ID if it is currently active.
 *
 * @param id The unique identifier of the alarm to stop.
 */
void stop_alarms(alarm_id_t id) {
    if (id != -1) {
        cancel_alarm(id);  
        id = -1;
    }
   
}
