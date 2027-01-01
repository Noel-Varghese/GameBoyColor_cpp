#include "Video.h"
#include "Shaders.h"
#include <SDL3/SDL.h>
#ifdef LEARNBOY_MOBILE
#include <GLES3/gl3.h>
#include <string>
constexpr GLenum kPixelOrder = GL_RGBA, kPixelType = GL_UNSIGNED_BYTE;
#else
#define GL_GLEXT_PROTOTYPES
#include <SDL3/SDL_opengl.h>
constexpr GLenum kPixelOrder = GL_BGRA, kPixelType = GL_UNSIGNED_INT_8_8_8_8_REV;
#endif

#define GL_FUNCS(X) \
  X(glCreateShader) X(glShaderSource) X(glCompileShader) X(glGetShaderiv) \
  X(glGetShaderInfoLog) X(glDeleteShader) X(glCreateProgram) X(glAttachShader) \
  X(glLinkProgram) X(glGetProgramiv) X(glDeleteProgram) X(glUseProgram) \
  X(glGetUniformLocation) X(glUniform1i) X(glUniform1f) X(glUniform2f) \
  X(glGenVertexArrays) X(glBindVertexArray) X(glDeleteVertexArrays) \
  X(glGenTextures) X(glBindTexture) X(glDeleteTextures) X(glTexImage2D) \
  X(glTexSubImage2D) X(glTexParameteri) X(glActiveTexture) X(glViewport) \
  X(glClearColor) X(glClear) X(glDisable) X(glDrawArrays)

#define DECLARE(n) static decltype(&::n) p_##n = nullptr;
GL_FUNCS(DECLARE)

static SDL_Window* window = nullptr;
static SDL_GLContext context = nullptr;
static GLuint program = 0, vao = 0, texture = 0;
static GLint u_mode, u_bright, u_out;

bool Video_setAttributes() {
#ifdef LEARNBOY_MOBILE
  return SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) &&
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0) &&
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
  return SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) &&
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) &&
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) &&
         SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
}

static GLuint compile(GLenum type, const char* src) {
  GLuint s = p_glCreateShader(type);
#ifdef LEARNBOY_MOBILE
  std::string es = src;
  es.replace(0, es.find('\n'), "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision highp sampler2D;");
  const char *text = es.c_str();
  p_glShaderSource(s, 1, &text, nullptr);
#else
  p_glShaderSource(s, 1, &src, nullptr);
#endif
  p_glCompileShader(s);
  GLint ok = 0;
  p_glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
  if (!ok) {
    char log[1024];
    p_glGetShaderInfoLog(s, sizeof(log), nullptr, log);
    SDL_SetError("shader compile: %s", log);
    p_glDeleteShader(s);
    return 0;
  }
  return s;
}

static void matchPixelOrder() {
#ifdef LEARNBOY_MOBILE
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_A, GL_ONE);
#endif
}

bool Video_init(SDL_Window* win) {
  window = win;
  context = SDL_GL_CreateContext(win);
  if (!context) return false;
  SDL_GL_SetSwapInterval(0);

#define LOAD(n) \
  p_##n = reinterpret_cast<decltype(p_##n)>(SDL_GL_GetProcAddress(#n)); \
  if (!p_##n) return SDL_SetError("missing %s", #n);
  GL_FUNCS(LOAD)

  const GLuint vs = compile(GL_VERTEX_SHADER, VERTEX_SRC);
  const GLuint fs = compile(GL_FRAGMENT_SHADER, FRAGMENT_SRC);
  if (!vs || !fs) return false;
  program = p_glCreateProgram();
  p_glAttachShader(program, vs);
  p_glAttachShader(program, fs);
  p_glLinkProgram(program);
  p_glDeleteShader(vs);
  p_glDeleteShader(fs);
  GLint ok = 0;
  p_glGetProgramiv(program, GL_LINK_STATUS, &ok);
  if (!ok) return SDL_SetError("shader link failed");

  u_mode = p_glGetUniformLocation(program, "mode");
  u_bright = p_glGetUniformLocation(program, "bright");
  u_out = p_glGetUniformLocation(program, "outSize");
  p_glGenVertexArrays(1, &vao);
  p_glGenTextures(1, &texture);
  p_glBindTexture(GL_TEXTURE_2D, texture);
  p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 160, 144, 0, kPixelOrder, kPixelType, nullptr);
  matchPixelOrder();
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return true;
}

void Video_shutdown() {
  if (!context) return;
  if (program) p_glDeleteProgram(program);
  if (vao) p_glDeleteVertexArrays(1, &vao);
  if (texture) p_glDeleteTextures(1, &texture);
  program = vao = texture = 0;
  SDL_GL_DestroyContext(context);
  context = nullptr;
}

void Video_clear(float r, float g, float b) {
  int w = 0, h = 0;
  SDL_GetWindowSizeInPixels(window, &w, &h);
  p_glViewport(0, 0, w, h);
  p_glDisable(GL_SCISSOR_TEST);
  p_glClearColor(r, g, b, 1.0f);
  p_glClear(GL_COLOR_BUFFER_BIT);
}

unsigned Video_createImage(const uint32_t* argb, int w, int h) {
  if (!context) return 0;
  GLuint id = 0;
  p_glGenTextures(1, &id);
  p_glBindTexture(GL_TEXTURE_2D, id);
  p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, kPixelOrder, kPixelType, argb);
  matchPixelOrder();
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return id;
}

#ifdef LEARNBOY_MOBILE
unsigned Video_createSprite(const uint32_t* argb, int w, int h) {
  if (!context) return 0;
  GLuint id = 0;
  p_glGenTextures(1, &id);
  p_glBindTexture(GL_TEXTURE_2D, id);
  p_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, kPixelOrder, kPixelType, argb);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_R, GL_BLUE);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_SWIZZLE_B, GL_RED);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  p_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  return id;
}
#endif

void Video_deleteImage(unsigned id) {
  const GLuint tex = id;
  if (context && tex) p_glDeleteTextures(1, &tex);
}

void Video_drawGame(const uint32_t* pixels, float x, float y, float w, float h,
                    int shader, float bright) {
  int ww = 0, wh = 0;
  SDL_GetWindowSizeInPixels(window, &ww, &wh);
  p_glViewport((int)x, (int)(wh - y - h), (int)w, (int)h);
  p_glDisable(GL_BLEND);
  p_glDisable(GL_SCISSOR_TEST);
  p_glActiveTexture(GL_TEXTURE0);
  p_glBindTexture(GL_TEXTURE_2D, texture);
  p_glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 160, 144, kPixelOrder, kPixelType, pixels);
  p_glUseProgram(program);
  p_glUniform1i(u_mode, shader);
  p_glUniform1f(u_bright, bright);
  p_glUniform2f(u_out, w, h);
  p_glBindVertexArray(vao);
  p_glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
