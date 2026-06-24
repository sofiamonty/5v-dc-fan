// Header inclusion and F_CPU definition for delay calculation
#define F_CPU 16000000UL
#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>
#include <avr/interrupt.h>
#include <stdint.h>
// Definition of I2C address for LCD and SCL clock speed for TWI
#define lcd 0x3E
#define SCL_CLOCK 100000L
// Baud rate settings
#define BAUD 9600
#define MYUBRR F_CPU/16/BAUD-1

// Global flags used below
volatile uint8_t paused = 0; // Pauses temperature-based fan control
volatile uint8_t manual_mode = 0; // Enables manual fan speed control
volatile uint8_t manual_input_from_pot = 0; // Used for potentiometer input
volatile uint8_t manual_speed = 0; // For user-defined speed in manual mode
volatile uint8_t pending_speed = 0; // Used to buffer desired speed changes

// USART Initialization for transmission only
void USART0_Init(unsigned int ubrr) {
UBRR0H = (unsigned char)(ubrr >> 8); 
UBRR0L = (unsigned char)ubrr; 
UCSR0B = (1 << TXEN0); // Enable transmission
UCSR0C = (1 << UCSZ01) | (1 << UCSZ00); // Frame rate: 8 data bits and 1 stop bit
}

// Transmits a single byte over USART0
void USART0_Transmit(unsigned char data) {
while (!(UCSR0A & (1 << UDRE0)));
UDR0 = data;
}

// Transmits a null-terminated string over USART0
void USART0_SendString(const char* str) {
while (*str) USART0_Transmit(*str++); // Loops through each character until the null terminator
}

// ADC Initialization with AVcc (5V) as reference and prescaler of 64
void ADC_Init(void) {
ADMUX = (1 << REFS0);
ADCSRA = (1 << ADEN) | (1 << ADPS2) | (1 << ADPS1);
}

// Performs a single ADC conversion
uint16_t ADC_Read(uint8_t channel) {
ADMUX = (ADMUX & 0xF0) | (channel & 0x0F); // Select ADC channel
ADCSRA |= (1 << ADSC); // Perform conversion
while (ADCSRA & (1 << ADSC)); // Wait until conversion is complete
return ADC; // Return 10-bit ADC result
}

//I2C (TWI) interface initialization with 100kHz SCL clock
void i2cinit(void) {
TWSR0 = 0x00; // Prescaler = 1
TWBR0 = ((F_CPU/SCL_CLOCK)-16)/2; // Bit rate set
}

// Send I2C START condition
void i2cstart(void) {
TWCR0 = (1<<TWSTA)|(1<<TWEN)|(1<<TWINT); // Initiate START condition
while (!(TWCR0 & (1<<TWINT))); // Wait for condition to complete
}

// Send I2C STOP condition
void i2cstop(void) {
TWCR0 = (1<<TWSTO)|(1<<TWEN)|(1<<TWINT); // Initiate STOP condition
_delay_ms(1); // Delay to ensure STOP is sent
}

// Write a single byte of data over I2C
void i2cwrite(uint8_t data) {
TWDR0 = data;
TWCR0 = (1<<TWEN)|(1<<TWINT); // Start transmission
while (!(TWCR0 & (1<<TWINT)));
}

// Send command byte to I2C via LCD
void lcd_sendcmd(uint8_t cmd) {
i2cstart(); 
i2cwrite(lcd << 1);
i2cwrite(0x80);
i2cwrite(cmd);
i2cstop();
}

// Send data byte to I2C via LCD
void lcd_senddata(uint8_t data) {
i2cstart();
i2cwrite(lcd << 1); 
i2cwrite(0x40); 
i2cwrite(data);
i2cstop();
}

// Initialize LCD with I2C interface using standard command sequence
void lcd_init(void) {
_delay_ms(50);
lcd_sendcmd(0x38); 
lcd_sendcmd(0x39); 
lcd_sendcmd(0x14);
lcd_sendcmd(0x70); 
lcd_sendcmd(0x56); 
lcd_sendcmd(0x6C); 
_delay_ms(200);
lcd_sendcmd(0x38); 
lcd_sendcmd(0x0C); 
lcd_sendcmd(0x01); 
_delay_ms(2);
}

// Set cursor position to specified column and row (0-indexed)
void lcd_setcursor(uint8_t col, uint8_t row) {
uint8_t address = (row == 0) ? col : (0x40 + col); // Row 0 starts at address 0x00, Row 1 starts at 0x40
lcd_sendcmd(0x80 | address);
}

// Print null-terminated string to LCD starting from cursor position
void lcd_print(const char* str) {
while (*str){
lcd_senddata(*str++);
}
}

// Initialize external interrupt INT0 on falling edge for emergency stop
void External_Interrupt_init(void) {
EICRA |= (1 << ISC01);
EIMSK |= (1 << INT0);
sei();
}

// ISR INT0 for external interrupt
ISR(INT0_vect) {
paused ^= 1; // When button is pressed, paused state is toggled
 
// Two different messages are seen on data visualizer depending on 'paused' state
if (paused) {
USART0_SendString("**Emergency - System paused!**\r\n");
} else {
USART0_SendString("System resumed!\r\n");
}
}

// Initialize Timer2 for PWM mode on OC2B (PD3)
void Timer_2_init() {
DDRD |= (1 << PD3);
TCCR2A |= (1 << COM2B1) | (1 << WGM21) | (1 << WGM20);
TCCR2B |= (1 << CS22);
OCR2B = 0;
}

/* This function checks if the button connected to a given pin is pressed with debounce delay.
If the button is pressed (active low), it returns 1*/
uint8_t is_button_pressed(volatile uint8_t *pin, uint8_t bit) {
if (!(*pin & (1 << bit))) {
_delay_ms(50);
if (!(*pin & (1 << bit))) return 1;
}
return 0;
}

// Display LCD status depending on mode and current state
void lcd_display_status(float temperature, uint8_t pwm, uint8_t paused, uint8_t manual_mode,
uint8_t pot_control, uint8_t pending_speed, uint8_t applied_speed) {
static uint8_t emergency_displayed = 0; // Flag to track whether emergency message has already been shown
char line[17];

// Emergency pause display
if (paused) {
if (!emergency_displayed) { // Display message once to avoid LCD flickering
lcd_setcursor(0, 0);
lcd_print("** EMERGENCY **");
lcd_setcursor(0, 1);
lcd_print("System Paused  ");
emergency_displayed = 1; 
}
return; // Skips updating other display info while paused
}

// If system is running again, reset emergency flag so emergency message can reappear, if needed
emergency_displayed = 0;

// Clear both LCD rows before new content - manual blanking
lcd_setcursor(0, 0);
lcd_print("                ");
lcd_setcursor(0, 1);
lcd_print("                ");

// Automatic mode display
if (!manual_mode) {
// Line 1 shows temperature with 1 decimal place
lcd_setcursor(0, 0);
snprintf(line, sizeof(line), "Temp: %2u.%01u C", (uint16_t)temperature, ((uint16_t)(temperature * 10)) % 10);
lcd_print(line);

// Line 2 shows current fan PWM value
lcd_setcursor(0, 1);
snprintf(line, sizeof(line), "Fan PWM: %3u", pwm);
lcd_print(line);
} else {
 
// Manual mode display
if (pot_control) {
// Manual mode using potentiometer
lcd_setcursor(0, 0);
lcd_print("Manual (POT)   ");
lcd_setcursor(0, 1);
snprintf(line, sizeof(line), "Speed: %3u     ", applied_speed);
lcd_print(line);
} else {
// Manual mode using buttons
lcd_setcursor(0, 0);
lcd_print("Manual (BTN)   ");
lcd_setcursor(0, 1);
snprintf(line, sizeof(line), "Pend:%3u Cur:%3u", pending_speed, applied_speed);
lcd_print(line);
}
}
}

int main(void) {
char buffer[32]; // General-purpose buffer for formatted strings

// Peripheral initializations
USART0_Init(MYUBRR);
ADC_Init();
External_Interrupt_init();
Timer_2_init();
i2cinit();
lcd_init();

// I/O pin setup
DDRB |= (1 << PB5); // LED output
// Emergency button - INT0 on PD2
DDRD &= ~(1 << PD2);
PORTD |= (1 << PD2);
// Manual control buttons on PORTB
DDRB &= ~((1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB4) | (1 << PB7));
PORTB |= (1 << PB0) | (1 << PB1) | (1 << PB2) | (1 << PB4) | (1 << PB7);

// Static variable to track last potentiometer value
static uint8_t last_manual_speed = 255; // Initialized to 255 (invalid) to ensure first read triggers update

while (1) {
// Emergency pause handling
if (paused) {
OCR2B = 0; // Stop fan
TCCR2A &= ~(1 << COM2B1);  // Disconnect PWM output
PORTB &= ~(1 << PB5);      // Turn off LED

// Show emergency message on LCD
lcd_display_status(0, 0, paused, manual_mode,
manual_input_from_pot, pending_speed, manual_speed);

_delay_ms(1000); // Slow polling while paused
continue; // Skip the rest of the loop
}

// Toggle between automatic and manual modes
if (is_button_pressed(&PINB, PB7)) {
manual_mode ^= 1;
USART0_SendString(manual_mode ? "Manual mode enabled\r\n" : "Automatic mode enabled\r\n");
}

// Toggle manual control type: potentiometer VS buttons
if (is_button_pressed(&PINB, PB0)) {
manual_input_from_pot ^= 1;
USART0_SendString(manual_input_from_pot ? "Potentiometer control enabled\r\n" : "Button control enabled\r\n");
}

// Manual mode operation
if (manual_mode) {
// Shows current manual status on LCD
lcd_display_status(0, manual_speed, paused, manual_mode,
manual_input_from_pot, pending_speed, manual_speed);
 
// Potentiometer control
if (manual_input_from_pot) {
uint16_t pot_value = ADC_Read(1);
manual_speed = pot_value / 4;

// Only send update if potentiometer value changes significantly (> 3) to reduce noise
if (abs((int)manual_speed - (int)last_manual_speed) > 3) {
snprintf(buffer, sizeof(buffer), "Potentiometer speed: %u\r\n", manual_speed);
USART0_SendString(buffer);
last_manual_speed = manual_speed;
}
} else {
// Button control
if (is_button_pressed(&PINB, PB1)) {
// Increase speed in discrete steps: 0 -> 63 -> 127 -> 191 -> 255
if (pending_speed == 0) pending_speed = 63;
else if (pending_speed == 63) pending_speed = 127;
else if (pending_speed == 127) pending_speed = 191;
else if (pending_speed == 191) pending_speed = 255;
// No change if speed is already at max (255)
snprintf(buffer, sizeof(buffer), "Pending speed: %u\r\n", pending_speed);
USART0_SendString(buffer);
}

if (is_button_pressed(&PINB, PB2)) {
// Decrease speed in discrete steps: 255 -> 191 -> 127 -> 63 -> 0
if (pending_speed == 255) pending_speed = 191;
else if (pending_speed == 191) pending_speed = 127;
else if (pending_speed == 127) pending_speed = 63;
else if (pending_speed == 63) pending_speed = 0;
// No change if speed is already at minimum (0)
snprintf(buffer, sizeof(buffer), "Pending speed: %u\r\n", pending_speed);
USART0_SendString(buffer);
}

// Apply selected speed
if (is_button_pressed(&PINB, PB4)) {
manual_speed = pending_speed;
snprintf(buffer, sizeof(buffer), "Speed applied: %u\r\n", manual_speed);
USART0_SendString(buffer);
}
}

// Manual speed
if (manual_speed > 0) {
OCR2B = manual_speed; // Set PWM cycle
TCCR2A |= (1 << COM2B1); // Enable PWM output
PORTB |= (1 << PB5); // Turn on LED
} else {
OCR2B = 0; // Fan off
TCCR2A &= ~(1 << COM2B1); // Disable PWM output
PORTB &= ~(1 << PB5); // Turn off LED
}

_delay_ms(250); // Slightly faster update
} else { // Automatic mode
 
// Read temperature from ADC0
uint16_t adc_value = ADC_Read(0);
float voltage = adc_value * 5.0 / 1024.0;
float temperature = voltage * 100.0;
uint16_t temp_centi = temperature * 100;

// Send temperature over UART
snprintf(buffer, sizeof(buffer), "Temp: %u.%02u C\r\n", temp_centi / 100, temp_centi % 100);
USART0_SendString(buffer);
// Update LCD with auto-mode status
lcd_display_status(temperature, OCR2B, paused, manual_mode,
manual_input_from_pot, pending_speed, manual_speed);
 
// Set LED based on temperature ranges
if (temperature < 25.0) {
OCR2B = 0;
TCCR2A &= ~(1 << COM2B1);
PORTB &= ~(1 << PB5);
} else {
TCCR2A |= (1 << COM2B1);
if (temperature < 30.0) OCR2B = 64;
else if (temperature < 35.0) OCR2B = 128;
else if (temperature < 40.0) OCR2B = 192;
else OCR2B = 255;
PORTB |= (1 << PB5);
}
_delay_ms(1000); // Wait before sending data again
}
}
}