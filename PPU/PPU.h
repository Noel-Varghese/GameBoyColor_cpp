#pragma once
#include <cstdint>

void PPU_init(bool cgb);
void PPU_tick(uint32_t dots);
uint8_t read(uint16_t add);
void write(uint16_t add, uint8_t val);
bool PPU_frame_ready();
const uint32_t *PPU_FrameBuffer();
bool PPU_LCD_ON();
bool PPU_VRAM_accessible();
bool PPU_OAM_accessible();//dedicated 160 byte memory region
