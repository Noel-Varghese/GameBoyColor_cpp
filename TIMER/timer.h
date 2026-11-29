#pragma once
#include <cstdint>

void time_init();//to initialize timer state
void timer_tick(uint8_t cycles);//CPU cycles
uint8_t timer_read(uint16_t address);//return timer registers value
void timer_write(uint16_t address, uint8_t val);//handle CPU writes
