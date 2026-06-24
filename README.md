# Temperature-Controlled Fan — ATmega 328PB Embedded Firmware

Embedded C firmware for an ATmega 328PB microcontroller driving a 5V DC 
fan based on ambient temperature readings, developed as a university 
group project.

## What it does

The firmware implements two operating modes:

- **Automatic mode** — fan speed regulated continuously via PWM based 
  on temperature sensor input through the ADC
- **Manual mode** — user sets fan speed directly

Switching between modes is handled cleanly without state loss or 
erratic output. Fan speed is controlled by computing PWM duty cycle 
from sensor readings in automatic mode and from user input in manual 
mode.

## Hardware

- Microcontroller: ATmega 328PB
- Fan: 5V DC, PWM-controlled
- Temperature sensor: connected via ADC input
- Operating at register level — no Arduino framework

## Tools

- Embedded C (AVR-GCC)
- Microchip Studio
- Oscilloscope for validation

## My contribution

Firmware logic for both operating modes, PWM configuration, ADC 
acquisition, and mode switching behaviour.