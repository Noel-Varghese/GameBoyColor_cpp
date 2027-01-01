#pragma once
#include <cstdint>
struct SDL_Window;

bool Video_setAttributes();
bool Video_init(SDL_Window* win);
void Video_shutdown();
void Video_clear(float r, float g, float b);
unsigned Video_createImage(const uint32_t* argb, int w, int h);
void Video_deleteImage(unsigned id);
#ifdef LEARNBOY_MOBILE
unsigned Video_createSprite(const uint32_t* argb, int w, int h);
#endif
void Video_drawGame(const uint32_t* pixels, float x, float y, float w, float h,
                    int shader, float bright);
