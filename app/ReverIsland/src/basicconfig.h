/*!
 * basicconfig setting
 * Copyright 2023 marksard
 * This software is released under the MIT license.
 * see https://opensource.org/licenses/MIT
 */ 

#pragma once
#include <Arduino.h>

// #define rev100
// #define PROTO

// GIPO割り当て
#define SW0 15
#define SW1 14
#define POT0 A0
#define POT1 A1
#define POT2 A2
#define PWM_POT0 10
#define PWM_POT1 11
#define PWM_POT2 12
#define S0 1
#define S1 2
#define S2 3
#define T0 13

#ifdef rev100
#define ROM1 6
#define ROM2 7
#else
#define ROM1 0
#define ROM2 8
#endif

#define CV A3

#define POTS_MAX 3
#define POTS_MAX_VALUE 4095
#define ADC_BIT 12
#define ADC_RESO 4096
#define PWM_RESO 4096

#define EEPROM_SLAVE_SDA 6
#define EEPROM_SLAVE_SCL 7

#define USE_EEPROM_EMULATION
#ifdef USE_EEPROM_EMULATION
// Need to be customized wiring according to the actual circuit. 
// This is for FV-1 power control. HIGH: power off, LOW: power on
#define FV1_PWR_EN 9
#endif
