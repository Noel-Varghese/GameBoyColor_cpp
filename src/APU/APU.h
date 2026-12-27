#pragma once
#include <cstdint>
// Audio processing unit

class StateStream;

void APU_init(bool is_CGB);//intializes the audio processing unit
void APU_ShutDown();       // releases the audio stream and cleans up
void APU_SetHeadless(bool on);  
void APU_TICK(uint8_t cycles);//advances the sound channels by CPU cycles
void APU_div_event();//clocks the APU frame sequencer
uint8_t APU_read(uint16_t add);//reads sound registers and wave RAM
void APU_write(uint16_t add, uint8_t val);//writes to sound registers and wave RAM
void APU_SetVolume(float v);  
void APU_Rebuffer();

void APU_state(StateStream &s);  
void APU_SetSpeed(int percent);  
void APU_Discard();
