#pragma once

constexpr const char* SHADER_NAMES[] = {"Off (raw pixels)", "GBC colors", "GBC LCD", "CRT",
    "DMG green", "GB Pocket", "LCD subpixels", "Smooth edges"};
constexpr int SHADER_COUNT = 8;

constexpr const char* VERTEX_SRC = R"(#version 330 core
out vec2 uv;
void main() {
  vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
  uv = vec2(p.x, 1.0 - p.y);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
})";

constexpr const char* FRAGMENT_SRC = R"(#version 330 core
in vec2 uv;
out vec4 color;
uniform sampler2D frame;
uniform int mode;
uniform float bright;
uniform vec2 outSize;
const vec2 GB = vec2(160.0, 144.0);

vec3 gbcColor(vec3 c) {
  return vec3(dot(c, vec3(26.0, 4.0, 2.0)),
              dot(c, vec3(0.0, 24.0, 8.0)),
              dot(c, vec3(6.0, 4.0, 22.0))) / 32.0;
}

const vec3 GREEN[4] = vec3[](vec3(15, 56, 15) / 255.0, vec3(48, 98, 48) / 255.0,
                             vec3(139, 172, 15) / 255.0, vec3(155, 188, 15) / 255.0);
const vec3 POCKET[4] = vec3[](vec3(42, 42, 36) / 255.0, vec3(98, 103, 87) / 255.0,
                              vec3(157, 162, 143) / 255.0, vec3(196, 207, 161) / 255.0);

vec3 px(ivec2 p) { return texelFetch(frame, clamp(p, ivec2(0), ivec2(159, 143)), 0).rgb; }

vec3 scale2x(vec2 st) {
  ivec2 p = ivec2(st * GB);
  vec2 q = fract(st * GB);
  vec3 P = px(p), A = px(p + ivec2(0, -1)), B = px(p + ivec2(1, 0)),
       C = px(p + ivec2(-1, 0)), D = px(p + ivec2(0, 1));
  if (q.x < 0.5 && q.y < 0.5) return (C == A && C != D && A != B) ? A : P;
  if (q.y < 0.5) return (A == B && A != C && B != D) ? B : P;
  if (q.x < 0.5) return (D == C && D != B && C != A) ? C : P;
  return (B == D && B != A && D != C) ? D : P;
}

void main() {
  vec2 st = uv;
  if (mode == 3) {
    vec2 c = uv * 2.0 - 1.0;
    c *= 1.0 + 0.03 * c.yx * c.yx;
    st = c * 0.5 + 0.5;
    if (any(lessThan(st, vec2(0.0))) || any(greaterThan(st, vec2(1.0)))) {
      color = vec4(0.0, 0.0, 0.0, 1.0);
      return;
    }
  }
  vec3 col = texture(frame, st).rgb;
  vec2 scale = outSize / GB;

  if (mode == 1 || mode == 2) col = gbcColor(col);
  if (mode == 2 && min(scale.x, scale.y) >= 3.0) {
    vec2 cell = fract(st * GB);
    if (cell.x < 1.0 / scale.x || cell.y < 1.0 / scale.y)
      col = mix(col, vec3(0.75), 0.25);
  }
  if (mode == 3) {
    if (scale.y >= 2.0)
      col *= 0.7 + 0.45 * sin(fract(st.y * GB.y) * 3.14159265);
    vec2 v = st * (1.0 - st);
    col *= pow(clamp(v.x * v.y * 16.0, 0.0, 1.0), 0.15);
  }
  if (mode == 4 || mode == 5) {
    int i = int(clamp(dot(col, vec3(0.299, 0.587, 0.114)) * 4.0, 0.0, 3.0));
    col = mode == 4 ? GREEN[i] : POCKET[i];
    vec2 cell = fract(st * GB);
    if (min(scale.x, scale.y) >= 3.0 && (cell.x < 1.0 / scale.x || cell.y < 1.0 / scale.y))
      col = mix(col, mode == 4 ? GREEN[3] : POCKET[3], 0.35);
  }
  if (mode == 6) {
    col = gbcColor(col);
    if (min(scale.x, scale.y) >= 3.0) {
      float f = fract(st.x * GB.x);
      col *= 1.0 + 0.35 * cos(6.2831853 * (vec3(f) - vec3(1.0, 3.0, 5.0) / 6.0));
      if (fract(st.y * GB.y) < 1.0 / scale.y) col *= 0.7;
    }
  }
  if (mode == 7) col = scale2x(st);
  color = vec4(col * bright, 1.0);
})";
