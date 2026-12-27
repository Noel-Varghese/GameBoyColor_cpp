#pragma once
#include <cstdint>

class StateStream;

void Timer_init(); // to initialize timer state
void TimerTick(uint8_t cycles);//CPU cycles
uint8_t Timer_read(uint16_t address);//return timer registers value
void Timer_write(uint16_t address, uint8_t val);//handle CPU writes
void Timer_state(StateStream &s);
