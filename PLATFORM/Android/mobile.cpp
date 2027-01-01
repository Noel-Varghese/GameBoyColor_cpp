#include "../Mobile.h"
#include "../../src/JOYPAD/JOYPAD.h"
#include "../../src/UI/AppState.h"
#include "../../src/UI/UI.h"
#include "../../src/Video/Video.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace mobile {
namespace {
constexpr float W = 160.0f, H = 144.0f;
constexpr float kMargin = 0.12f;

enum Control { PAD, BUTTON_A, BUTTON_B, SELECT, START, MENU, FAST, SAVE, LOAD, SWAP, CONTROLS };
static_assert(CONTROLS == UI_CONTROLS, "one saved place for each control");

const char *const kArt[CONTROLS] = {"dpad", "a", "b", "select", "start", "menu", "fast", "save", "load", "swap"};
const char *const kNames[CONTROLS] = {"D-pad", "A", "B", "SELECT", "START", "MENU", ">>", "SAVE", "LOAD", "SWAP"};
const char *const kFolders[UI_THEMES] = {"classic", "outline"};
const char *const kWays[] = {"u", "d", "l", "r", "ul", "ur", "dl", "dr"};

const char *const kIcons[(int)Icon::Count][12] = {
    {"............", "............", "..########..", ".##########.", "###.####.###", "##...####.##", "###.####.###", "############", "####....####", "###......###", ".#........#.", "............"},
    {"##########..", "#.#....#.##.", "#.#....#.###", "#.######.###", "#..........#", "#.########.#", "#.#......#.#", "#.#.####.#.#", "#.#......#.#", "#.#.####.#.#", "#.#......#.#", "############"},
    {".....##.....", ".....##.....", "....####....", "...######...", "############", "############", "...######...", "....####....", ".....##.....", ".....##...#.", ".........###", "..........#."},
    {".....##.....", "..#.####.#..", ".##########.", "..########..", ".###....###.", "####....####", "####....####", ".###....###.", "..########..", ".##########.", "..#.####.#..", ".....##....."},
    {"..##........", "..####......", "..######....", "..########..", "..##########", "..##########", "..########..", "..######....", "..####......", "..##........", "............", "............"},
    {"............", ".####.......", ".#..#.......", ".#...######.", ".#........#.", ".##########.", ".##########.", ".##########.", ".##########.", ".##########.", ".##########.", "............"},
    {"............", "#.....#.....", "##....##....", "###...###...", "####..####..", "#####.#####.", "#####.#####.", "####..####..", "###...###...", "##....##....", "#.....#.....", "............"},
    {"############", "#..........#", "#..........#", "#..........#", "#..........#", "#..........#", "#..........#", "############", ".....##.....", ".....##.....", "...######...", "............"},
    {".....##.....", ".....##.....", "....####....", "....####....", "############", ".##########.", "..########..", "...######...", "..########..", "..###..###..", ".##......##.", "............"},
    {".......####.", "......#....#", ".....#.....#", "....#..#...#", "...#..#...#.", "..#..#...#..", ".#...#..#...", "#...#..#....", "#.....#.....", "#....#......", ".####.......", "............"},
    {"............", "...######...", ".##......##.", "##........##", "...######...", "..##....##..", "............", "....####....", "...##..##...", "............", ".....##.....", ".....##....."},
    {"............", "...#####....", "..##...##...", ".##.....##..", "##.......##.", "##......####", "##.......##.", "##..........", ".##.........", "..##...##...", "...#####....", "............"},
    {"#.....####..", ".#...#....#.", "..#.#.....#.", "...#...#..#.", "....#.#..#..", "...#.#..#...", "..#...##....", ".#..#..#....", ".#.....##...", ".#....#..#..", "..####....#.", "...........#"},
    {"############", "#..........#", "#.##....##.#", "#..##..##..#", "#...####...#", "#....##....#", "#...####...#", "#..##..##..#", "#.##....##.#", "#..........#", "############", "............"},
    {".....##.....", ".....##.....", ".....##.....", "..#..##..#..", "..##.##.##..", "...######...", "....####....", ".....##.....", "#..........#", "#..........#", "############", "............"},
    {".....##.....", "....####....", "...######...", "..##.##.##..", "..#..##..#..", ".....##.....", ".....##.....", ".....##.....", "#..........#", "#..........#", "############", "............"},
    {"..######....", "..#....##...", "..#....#.#..", "..#....####.", "..#.......#.", "..#.#####.#.", "..#.......#.", "..#.#####.#.", "..#.......#.", "..#.#####.#.", "..#.......#.", "..#########."},
    {"#####..#####", "#####..#####", "#####..#####", "#####..#####", "#####..#####", "............", "............", "#####..#####", "#####..#####", "#####..#####", "#####..#####", "#####..#####"},
    {".....##.....", "..#..##..#..", ".##..##..##.", "##...##...##", "##...##...##", "##...##...##", "##........##", "##........##", ".##......##.", ".###....###.", "..########..", "...######..."},
    {"............", "....##......", "...##.......", "..##........", ".##.........", "############", "############", ".##.........", "..##........", "...##.......", "....##......", "............"},
};

struct Box {
  float x, y, w, h;
};

struct Layout {
  SDL_FRect screen;
  Box box[CONTROLS];
};

struct Art {
  unsigned texture = 0;
  float w = 0, h = 0;
};

struct Press {
  SDL_FingerID finger;
  int control;
  ImVec2 start = ImVec2(0, 0), grip = ImVec2(0, 0);
  bool dragged = false;
};

std::map<std::string, Art> arts;
int art_theme = -1;

std::vector<Press> presses;
int waiting = -1;
int waiting_frames = 0;
int swap_player = 0;

double gesture = -1.0;
bool upright = false;

bool editor = false;
int picked = -1;
bool dragging = false;
bool moved = false;
ImVec2 grip;

int orientation(const SDL_FRect &s) { return s.h >= s.w ? 0 : 1; }

Layout defaults(const SDL_FRect &s) {
  const float right = s.x + s.w, bottom = s.y + s.h;
  Layout l{};
  auto put = [&](int c, float x, float y, float w, float h) { l.box[c] = {x, y, w, h}; };
  if (orientation(s) == 0) {
    const float u = std::min(s.w / 100.0f, s.h / 178.0f);
    const float bar = 14.0f * u, centre = s.x + s.w * 0.5f, top = s.y + 7.0f * u;
    l.screen = {s.x, s.y + bar, s.w, std::min(s.w * H / W, s.h - bar - 70.0f * u)};
    const float middle = (l.screen.y + l.screen.h + bottom) * 0.5f - 3.0f * u;
    put(PAD, s.x + 24.0f * u, middle, 38.0f * u, 38.0f * u);
    put(BUTTON_A, right - 13.0f * u, middle - 7.0f * u, 20.0f * u, 20.0f * u);
    put(BUTTON_B, right - 34.0f * u, middle + 7.0f * u, 20.0f * u, 20.0f * u);
    put(SELECT, centre - 12.0f * u, bottom - 7.5f * u, 18.0f * u, 8.0f * u);
    put(START, centre + 12.0f * u, bottom - 7.5f * u, 18.0f * u, 8.0f * u);
    put(MENU, s.x + 8.0f * u, top, 11.0f * u, 11.0f * u);
    put(SAVE, centre - 9.0f * u, top, 11.0f * u, 11.0f * u);
    put(LOAD, centre + 9.0f * u, top, 11.0f * u, 11.0f * u);
    put(FAST, right - 8.0f * u, top, 11.0f * u, 11.0f * u);
    put(SWAP, centre, l.screen.y + l.screen.h + 10.0f * u, 12.0f * u, 12.0f * u);
  } else {
    const float u = std::min(s.h / 100.0f, s.w / 133.0f);
    const float between = s.w - 94.0f * u, top = s.y + 9.0f * u;
    if (between >= s.h * W / H * 0.8f)
      l.screen = {s.x + 50.0f * u, s.y, between, s.h};
    else
      l.screen = {s.x, s.y, s.w, s.h};
    put(PAD, s.x + 26.0f * u, bottom - 38.0f * u, 42.0f * u, 42.0f * u);
    put(BUTTON_A, right - 13.0f * u, bottom - 47.0f * u, 20.0f * u, 20.0f * u);
    put(BUTTON_B, right - 34.0f * u, bottom - 33.0f * u, 20.0f * u, 20.0f * u);
    put(SELECT, s.x + 26.0f * u, bottom - 8.0f * u, 18.0f * u, 8.0f * u);
    put(START, right - 26.0f * u, bottom - 8.0f * u, 18.0f * u, 8.0f * u);
    put(MENU, s.x + 9.0f * u, top, 12.0f * u, 12.0f * u);
    put(SAVE, s.x + 26.0f * u, top, 12.0f * u, 12.0f * u);
    put(LOAD, right - 26.0f * u, top, 12.0f * u, 12.0f * u);
    put(FAST, right - 9.0f * u, top, 12.0f * u, 12.0f * u);
    put(SWAP, right - 9.0f * u, s.y + 27.0f * u, 12.0f * u, 12.0f * u);
  }
  return l;
}

Layout layout(SDL_Window *win) {
  const SDL_FRect s = safe_area(win);
  Layout l = defaults(s);
  for (int i = 0; i < CONTROLS; i++) {
    const UIControl &place = g_ui.place[orientation(s)][i];
    Box &b = l.box[i];
    if (place.x >= 0 && place.y >= 0) {
      b.x = s.x + place.x * s.w;
      b.y = s.y + place.y * s.h;
    }
    b.w *= place.size;
    b.h *= place.size;
  }
  return l;
}

uint8_t at(const Layout &l, float x, float y) {
  uint8_t down = 0;
  const Box &pad = l.box[PAD];
  const float r = std::min(pad.w, pad.h) * 0.5f;
  const float dx = x - pad.x, dy = y - pad.y, far = std::sqrt(dx * dx + dy * dy);
  if (far < r * 1.35f && far > r * 0.18f) {
    if (dx > far * 0.38f)
      down |= JOY_RIGHT;
    if (dx < -far * 0.38f)
      down |= JOY_LEFT;
    if (dy < -far * 0.38f)
      down |= JOY_UP;
    if (dy > far * 0.38f)
      down |= JOY_DOWN;
  }
  auto round = [&](const Box &c) { return std::hypot(x - c.x, y - c.y) < std::min(c.w, c.h) * 0.675f; };
  if (round(l.box[BUTTON_A]))
    down |= JOY_A;
  if (round(l.box[BUTTON_B]))
    down |= JOY_B;
  auto pill = [&](const Box &p) { return std::fabs(x - p.x) < p.w * 0.5f + p.h * 0.4f && std::fabs(y - p.y) < p.h * 1.1f; };
  if (pill(l.box[SELECT]))
    down |= JOY_SELECT;
  if (pill(l.box[START]))
    down |= JOY_START;
  return down;
}

bool hit(const Box &b, float x, float y) { return std::fabs(x - b.x) < b.w * 0.65f && std::fabs(y - b.y) < b.h * 0.65f; }

int extraAt(const Layout &l, float x, float y) {
  if (swap_player && hit(l.box[SWAP], x, y))
    return SWAP;
  for (int i = MENU; i < SWAP; i++)
    if (hit(l.box[i], x, y))
      return i;
  return -1;
}

bool onSwap(SDL_FingerID finger) {
  return std::any_of(presses.begin(), presses.end(),
                     [&](const Press &p) { return p.finger == finger && p.control == SWAP; });
}

void dragSwap(const SDL_FRect &s, const Box &b, Press &p, float x, float y) {
  p.dragged = p.dragged || std::hypot(x - p.start.x, y - p.start.y) > std::min(s.w, s.h) * 0.04f;
  if (!p.dragged)
    return;
  UIControl &place = g_ui.place[orientation(s)][SWAP];
  place.x = (std::clamp(x + p.grip.x, s.x + b.w * 0.5f, s.x + s.w - b.w * 0.5f) - s.x) / s.w;
  place.y = (std::clamp(y + p.grip.y, s.y + b.h * 0.5f, s.y + s.h - b.h * 0.5f) - s.y) / s.h;
}

bool held(int control) {
  return std::any_of(presses.begin(), presses.end(), [&](const Press &p) { return p.control == control; });
}

void loadArt(const std::string &name) {
  Art a;
  int w = 0, h = 0;
  std::vector<uint32_t> pixels;
  if (platform::load_image(std::string("themes/") + kFolders[art_theme] + "/" + name + ".png", w, h, pixels)) {
    a.texture = Video_createSprite(pixels.data(), w, h);
    a.w = (float)w;
    a.h = (float)h;
  }
  arts[name] = a;
}

Art art(const std::string &name) {
  if (art_theme != g_ui.theme) {
    free_art();
    art_theme = g_ui.theme;
    for (int i = 0; i < CONTROLS; i++) {
      loadArt(kArt[i]);
      if (i != PAD)
        loadArt(std::string(kArt[i]) + "_on");
    }
    for (const char *way : kWays)
      loadArt(std::string(kArt[PAD]) + "_" + way);
  }
  return arts[name];
}

void picture(ImDrawList *dl, int control, const Box &b, const std::string &suffix, int alpha) {
  const Art a = art(kArt[control] + suffix);
  if (a.texture) {
    const float k = std::min(b.w / a.w, b.h / a.h);
    const float hw = a.w * k * (0.5f + kMargin), hh = a.h * k * (0.5f + kMargin);
    dl->AddImage((ImTextureID)(intptr_t)a.texture, ImVec2(b.x - hw, b.y - hh), ImVec2(b.x + hw, b.y + hh),
                 ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, alpha));
    return;
  }
  const float size = std::min(b.w, b.h) * 0.4f;
  const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, 10000.0f, 0.0f, kNames[control]);
  dl->AddRectFilled(ImVec2(b.x - b.w * 0.5f, b.y - b.h * 0.5f), ImVec2(b.x + b.w * 0.5f, b.y + b.h * 0.5f),
                    IM_COL32(255, 255, 255, suffix.empty() ? alpha / 5 : alpha / 2), std::min(b.w, b.h) * 0.3f);
  dl->AddText(ImGui::GetFont(), size, ImVec2(b.x - ts.x * 0.5f, b.y - ts.y * 0.5f), IM_COL32(255, 255, 255, alpha),
              kNames[control]);
}

int idleAlpha() { return g_ui.opacity * 255 / 100; }

int litAlpha() { return std::min(255, (g_ui.opacity + 25) * 255 / 100); }

void editorPanel(const Layout &l, const SDL_FRect &s, ImVec2 &from, ImVec2 &to) {
  const float wide = std::min(l.screen.w, s.w) * 0.86f;
  ImGui::SetNextWindowPos(ImVec2(l.screen.x + l.screen.w * 0.5f, l.screen.y + l.screen.h * 0.5f), ImGuiCond_Always,
                          ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(wide, 0));
  ImGui::Begin("##panel", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
  const int side = orientation(s);
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextUnformatted("Drag a button to move it.");
  ImGui::TextDisabled("%s", side == 0 ? "This is the upright layout. Turn the phone for the sideways one."
                                      : "This is the sideways layout. Turn the phone for the upright one.");
  ImGui::PopTextWrapPos();
  const float inner = ImGui::GetContentRegionAvail().x;
  if (picked >= 0) {
    const std::string title = std::string("Size of ") + kNames[picked];
    UIControl &place = g_ui.place[side][picked];
    int percent = (int)std::lround(place.size * 100.0f);
    const UI_SliderResult slid = UI_slider(title.c_str(), &percent, 60, 160, "%", inner);
    if (slid.changed)
      place.size = percent / 100.0f;
    if (slid.released)
      Setting_save();
  } else {
    ImGui::TextDisabled("Tap a button to resize it.");
  }
  const float half = std::floor((inner - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
  if (ImGui::Button("Reset", ImVec2(half, 0))) {
    for (UIControl &c : g_ui.place[side])
      c = UIControl();
    picked = -1;
    Setting_save();
  }
  ImGui::SameLine();
  if (ImGui::Button("Done", ImVec2(half, 0)))
    close_editor();
  from = ImGui::GetWindowPos();
  to = ImVec2(from.x + ImGui::GetWindowWidth(), from.y + ImGui::GetWindowHeight());
  ImGui::End();
}
}

SDL_FRect safe_area(SDL_Window *win) {
  int w = 0, h = 0;
  SDL_GetWindowSize(win, &w, &h);
  SDL_Rect r{0, 0, w, h};
  if (!SDL_GetWindowSafeArea(win, &r) || r.w <= 0 || r.h <= 0)
    r = {0, 0, w, h};
  return {(float)r.x, (float)r.y, (float)r.w, (float)r.h};
}

SDL_FRect screen_area(SDL_Window *win) { return layout(win).screen; }

uint8_t buttons_down(SDL_Window *win) {
  const Layout l = layout(win);
  int w = 0, h = 0;
  SDL_GetWindowSize(win, &w, &h);
  uint8_t down = 0;
  int devices = 0;
  SDL_TouchID *ids = SDL_GetTouchDevices(&devices);
  for (int i = 0; ids && i < devices; i++) {
    if (SDL_GetTouchDeviceType(ids[i]) != SDL_TOUCH_DEVICE_DIRECT)
      continue;
    int count = 0;
    SDL_Finger **fingers = SDL_GetTouchFingers(ids[i], &count);
    for (int f = 0; fingers && f < count; f++)
      if (!onSwap(fingers[f]->id))
        down |= at(l, fingers[f]->x * w, fingers[f]->y * h);
    SDL_free(fingers);
  }
  SDL_free(ids);
  return down;
}

void finger_event(SDL_Window *win, const SDL_Event &e) {
  if (e.type != SDL_EVENT_FINGER_DOWN && e.type != SDL_EVENT_FINGER_UP && e.type != SDL_EVENT_FINGER_CANCELED &&
      e.type != SDL_EVENT_FINGER_MOTION)
    return;
  int w = 0, h = 0;
  SDL_GetWindowSize(win, &w, &h);
  const float x = e.tfinger.x * w, y = e.tfinger.y * h;
  const Layout l = layout(win);
  const int on = extraAt(l, x, y);
  if (e.type == SDL_EVENT_FINGER_DOWN) {
    if (on >= 0 && SDL_GetTouchDeviceType(e.tfinger.touchID) == SDL_TOUCH_DEVICE_DIRECT) {
      Press press{e.tfinger.fingerID, on};
      press.start = ImVec2(x, y);
      press.grip = ImVec2(l.box[on].x - x, l.box[on].y - y);
      presses.push_back(press);
    }
    return;
  }
  for (size_t i = 0; i < presses.size(); i++) {
    Press &press = presses[i];
    if (press.finger != e.tfinger.fingerID)
      continue;
    if (e.type == SDL_EVENT_FINGER_MOTION) {
      if (press.control == SWAP)
        dragSwap(safe_area(win), l.box[SWAP], press, x, y);
      return;
    }
    if (press.dragged) {
      Setting_save();
    } else if (e.type == SDL_EVENT_FINGER_UP && press.control == on) {
      waiting = on;
      waiting_frames = on == FAST ? 0 : 3;
    }
    presses.erase(presses.begin() + (long)i);
    break;
  }
}

Action take_action(SDL_Window *win) {
  if (waiting < 0)
    return Action::None;
  if (waiting_frames > 0) {
    waiting_frames--;
    return Action::None;
  }
  const ImVec2 pressed = ImGui::GetIO().MouseClickedPos[0];
  if (waiting != FAST && ImGui::IsMouseDown(0) && hit(layout(win).box[waiting], pressed.x, pressed.y))
    return Action::None;
  const int control = waiting;
  waiting = -1;
  switch (control) {
  case MENU: return Action::Menu;
  case FAST: return Action::Fast;
  case SAVE: return Action::Save;
  case LOAD: return Action::Load;
  case SWAP: return Action::Swap;
  default:   return Action::None;
  }
}

void release_all() {
  presses.clear();
  waiting = -1;
}

void set_swap(int player) {
  swap_player = player;
  if (player)
    return;
  presses.erase(std::remove_if(presses.begin(), presses.end(), [](const Press &p) { return p.control == SWAP; }),
                presses.end());
  if (waiting == SWAP)
    waiting = -1;
}

void draw_buttons(SDL_Window *win, uint8_t down, bool fast) {
  const Layout l = layout(win);
  ImDrawList *dl = ImGui::GetBackgroundDrawList();
  std::string way;
  if (down & JOY_UP)
    way += 'u';
  else if (down & JOY_DOWN)
    way += 'd';
  if (down & JOY_LEFT)
    way += 'l';
  else if (down & JOY_RIGHT)
    way += 'r';
  picture(dl, PAD, l.box[PAD], way.empty() ? "" : "_" + way, way.empty() ? idleAlpha() : litAlpha());
  auto show = [&](int c, bool on) { picture(dl, c, l.box[c], on ? "_on" : "", on ? litAlpha() : idleAlpha()); };
  show(BUTTON_A, down & JOY_A);
  show(BUTTON_B, down & JOY_B);
  show(SELECT, down & JOY_SELECT);
  show(START, down & JOY_START);
  show(MENU, held(MENU));
  show(FAST, fast || held(FAST));
  show(SAVE, held(SAVE));
  show(LOAD, held(LOAD));
  if (!swap_player)
    return;
  show(SWAP, held(SWAP));
  const Box &swap = l.box[SWAP];
  const float r = swap.w * 0.2f;
  const ImVec2 corner(swap.x + swap.w * 0.4f, swap.y + swap.h * 0.4f);
  const char number[2] = {(char)('0' + swap_player), 0};
  const float size = r * 1.5f;
  const ImVec2 ts = ImGui::GetFont()->CalcTextSizeA(size, 10000.0f, 0.0f, number);
  dl->AddCircleFilled(corner, r, UI_Accent(1.0f));
  dl->AddText(ImGui::GetFont(), size, ImVec2(corner.x - ts.x * 0.5f, corner.y - ts.y * 0.5f), IM_COL32(0, 0, 0, 255),
              number);
}

void preview(float width) {
  const float h = std::floor(width * 0.3f);
  const ImVec2 from = ImGui::GetCursorScreenPos();
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(from, ImVec2(from.x + width, from.y + h), IM_COL32(0, 0, 0, 255), 12.0f);
  const float y = from.y + h * 0.5f;
  picture(dl, PAD, {from.x + width * 0.17f, y, h * 0.76f, h * 0.76f}, "", idleAlpha());
  picture(dl, BUTTON_B, {from.x + width * 0.44f, y, h * 0.5f, h * 0.5f}, "", idleAlpha());
  picture(dl, BUTTON_A, {from.x + width * 0.62f, y, h * 0.5f, h * 0.5f}, "_on", litAlpha());
  picture(dl, SAVE, {from.x + width * 0.84f, y, h * 0.45f, h * 0.45f}, "", idleAlpha());
  ImGui::Dummy(ImVec2(width, h));
}

namespace {
void miniScreen(ImDrawList *dl, ImVec2 a, ImVec2 b, int game) {
  const float w = b.x - a.x, h = b.y - a.y, ground = b.y - h * 0.24f;
  dl->AddRectFilled(a, b, game ? IM_COL32(104, 84, 184, 255) : IM_COL32(86, 156, 98, 255));
  dl->AddRectFilled(ImVec2(a.x, ground), b, game ? IM_COL32(62, 50, 118, 255) : IM_COL32(48, 100, 62, 255));
  const float bob = std::fabs(std::sin((float)ImGui::GetTime() * 4.0f)) * h * 0.1f;
  const float side = w * 0.15f, x = a.x + w * (game ? 0.62f : 0.22f), y = ground - side - bob;
  dl->AddRectFilled(ImVec2(x, y), ImVec2(x + side, y + side),
                    game ? IM_COL32(255, 150, 170, 255) : IM_COL32(255, 224, 120, 255), side * 0.25f);
  dl->AddText(ImGui::GetFont(), h * 0.3f, ImVec2(a.x + w * 0.08f, a.y + h * 0.08f), IM_COL32(255, 255, 255, 255),
              game ? "P2" : "P1");
}

void tapRing(ImDrawList *dl, ImVec2 at, float size, float t) {
  dl->AddCircleFilled(at, size * (0.04f + 0.05f * t), IM_COL32(255, 255, 255, (int)(150 * (1.0f - t))));
  dl->AddCircle(at, size * (0.06f + 0.12f * t), IM_COL32(255, 255, 255, (int)(255 * (1.0f - t))), 0, size * 0.012f);
}
}

bool link_card(bool split, const char *label, float width, bool selected) {
  const float pad = width * 0.07f, wide = width * 0.72f, high = wide * 1.75f;
  const float height = high + ImGui::GetTextLineHeight() + pad * 3.0f;
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + width, a.y + height);
  ImGui::PushID(label);
  bool clicked = ImGui::InvisibleButton("card", ImVec2(width, height));
  ImGui::PopID();
  const ImVec2 dragged = ImGui::GetMouseDragDelta(0);
  if (dragged.x != 0.0f || dragged.y != 0.0f)
    clicked = false;

  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(a, b, selected ? UI_Accent(0.16f) : IM_COL32(32, 32, 36, 255), pad);
  dl->AddRect(a, b, selected ? UI_Accent(0.95f) : IM_COL32(62, 62, 68, 255), pad, 0, selected ? 4.0f : 1.5f);

  const ImVec2 p(a.x + (width - wide) * 0.5f, a.y + pad), q(p.x + wide, p.y + high);
  dl->AddRectFilled(p, q, IM_COL32(0, 0, 0, 255), wide * 0.1f);
  dl->AddRect(p, q, IM_COL32(110, 110, 118, 255), wide * 0.1f, 0, 2.0f);

  const float beat = (float)std::fmod(ImGui::GetTime(), 3.2);
  const int playing = beat < 1.6f ? 0 : 1;
  const float into = std::fmod(beat, 1.6f);
  const float press = into > 1.15f ? (into - 1.15f) / 0.45f : -1.0f;
  const float edge = wide * 0.07f, inner = wide - 2.0f * edge, top = p.y + high * 0.1f;

  auto control = [&](int c, float x, float y, float size, bool on) {
    picture(dl, c, {p.x + wide * x, p.y + high * y, wide * size, wide * size}, on ? "_on" : "",
            on ? litAlpha() : idleAlpha());
  };
  control(PAD, 0.27f, 0.82f, 0.36f, false);
  control(BUTTON_A, 0.8f, 0.79f, 0.2f, false);
  control(BUTTON_B, 0.62f, 0.86f, 0.2f, false);

  if (split) {
    const float gap = edge * 0.6f, sw = (inner - gap) * 0.5f, sh = sw * H / W, y = top + sh * 0.4f;
    for (int i = 0; i < 2; i++) {
      const ImVec2 from(p.x + edge + i * (sw + gap), y), to(from.x + sw, y + sh);
      miniScreen(dl, from, to, i);
      if (i == playing)
        dl->AddRect(ImVec2(from.x - 3, from.y - 3), ImVec2(to.x + 3, to.y + 3), UI_Accent(1.0f), 0.0f, 0, 3.0f);
      else if (press >= 0.0f)
        tapRing(dl, ImVec2(from.x + sw * 0.5f, y + sh * 0.5f), wide, press);
    }
  } else {
    miniScreen(dl, ImVec2(p.x + edge, top), ImVec2(p.x + edge + inner, top + inner * H / W), playing);
    control(SWAP, 0.5f, 0.64f, 0.2f, press >= 0.0f && press < 0.5f);
    if (press >= 0.0f)
      tapRing(dl, ImVec2(p.x + wide * 0.5f, p.y + high * 0.64f), wide, press);
  }

  const ImVec2 ts = ImGui::CalcTextSize(label);
  dl->AddText(ImVec2(std::floor(a.x + (width - ts.x) * 0.5f), q.y + pad),
              selected ? UI_Accent(1.0f) : ImGui::GetColorU32(ImGuiCol_Text), label);
  return clicked;
}

bool tile(Icon icon, const char *label, float width, float height, bool active, bool enabled) {
  const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + width, a.y + height);
  ImGui::PushID(label);
  ImGui::BeginDisabled(!enabled);
  bool clicked = ImGui::InvisibleButton("tile", ImVec2(width, height));
  const bool held_down = ImGui::IsItemActive();
  ImGui::EndDisabled();
  ImGui::PopID();
  const ImVec2 dragged = ImGui::GetMouseDragDelta(0);
  if (dragged.x != 0.0f || dragged.y != 0.0f)
    clicked = false;

  ImDrawList *dl = ImGui::GetWindowDrawList();
  const float round = std::min(width, height) * 0.16f;
  dl->AddRectFilled(a, b, held_down ? UI_Accent(0.45f) : active ? UI_Accent(0.20f) : IM_COL32(32, 32, 36, 255), round);
  if (active)
    UI_DrawGlow(dl, a, b, round);
  dl->AddRect(a, b, active ? UI_Accent(0.95f) : IM_COL32(62, 62, 68, 255), round, 0, active ? 3.0f : 1.5f);

  ImFont *font = ImGui::GetFont();
  float text = ImGui::GetFontSize() * 0.9f;
  ImVec2 size = font->CalcTextSizeA(text, 100000.0f, 0.0f, label);
  const float room = width - ImGui::GetFontSize() * 0.6f;
  if (size.x > room) {
    text *= room / size.x;
    size = font->CalcTextSizeA(text, 100000.0f, 0.0f, label);
  }
  const float art_size = std::min(width * 0.45f, height * 0.5f);
  const float dot = std::max(1.0f, std::floor(art_size / 12.0f));
  const float gap = dot * 1.5f;
  const float top = std::floor(a.y + (height - 12.0f * dot - gap - size.y) * 0.5f);
  const float left = std::floor(a.x + (width - 12.0f * dot) * 0.5f);
  const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text, enabled ? 1.0f : 0.35f);
  const ImU32 colour = UI_Accent(enabled ? 1.0f : 0.35f);
  const char *const *rows = kIcons[(int)icon];
  for (int y = 0; y < 12; y++)
    for (int x = 0; x < 12; x++)
      if (rows[y][x] == '#')
        dl->AddRectFilled(ImVec2(left + x * dot, top + y * dot), ImVec2(left + (x + 1) * dot, top + (y + 1) * dot), colour);
  dl->AddText(font, text, ImVec2(std::floor(a.x + (width - size.x) * 0.5f), top + 12.0f * dot + gap), ink, label);
  return clicked;
}

void begin_sheet(SDL_Window *win, bool opened) {
  const SDL_FRect s = safe_area(win);
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  if (opened)
    ImGui::SetNextWindowFocus();
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(16, 16, 19, 255));
  ImGui::Begin("##sheet", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(2);
  const ImVec2 pad = ImGui::GetStyle().WindowPadding;
  ImGui::SetCursorScreenPos(ImVec2(s.x + pad.x, s.y + pad.y));
  ImGui::BeginChild("list", ImVec2(s.w - 2 * pad.x, s.h - 2 * pad.y));
}

void end_sheet() {
  drag_scroll();
  ImGui::EndChild();
  ImGui::End();
}

void drag_scroll() {
  const ImGuiIO &io = ImGui::GetIO();
  const float edge = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - ImGui::GetStyle().ScrollbarSize;
  if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows | ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) ||
      !ImGui::IsMouseDragging(0) || io.MouseClickedPos[0].x >= edge)
    return;
  if (gesture != io.MouseClickedTime[0]) {
    gesture = io.MouseClickedTime[0];
    const ImVec2 moved_by = ImGui::GetMouseDragDelta(0);
    upright = std::fabs(moved_by.y) > std::fabs(moved_by.x);
  }
  if (!upright)
    return;
  ImGui::ClearActiveID();
  ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
}

bool scrolled(double pressed_at) { return upright && gesture == pressed_at; }

void open_editor() {
  editor = true;
  picked = -1;
  dragging = false;
}

void close_editor() {
  if (editor)
    Setting_save();
  editor = false;
  dragging = false;
}

bool editing() { return editor; }

void reset_layout() {
  for (auto &side : g_ui.place)
    for (UIControl &c : side)
      c = UIControl();
  Setting_save();
}

void draw_editor(SDL_Window *win) {
  const SDL_FRect s = safe_area(win);
  const int side = orientation(s);
  const ImGuiIO &io = ImGui::GetIO();
  ImGui::SetNextWindowPos(ImVec2(0, 0));
  ImGui::SetNextWindowSize(io.DisplaySize);
  ImGui::PushStyleColor(ImGuiCol_WindowBg, IM_COL32(0, 0, 0, 255));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::Begin("##editor", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                   ImGuiWindowFlags_NoBringToFrontOnFocus);
  ImGui::PopStyleVar(2);
  ImGui::PopStyleColor();

  Layout l = layout(win);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->AddRect(ImVec2(l.screen.x + 2, l.screen.y + 2), ImVec2(l.screen.x + l.screen.w - 2, l.screen.y + l.screen.h - 2),
              IM_COL32(90, 90, 96, 255), 8.0f, 0, 2.0f);
  ImVec2 from, to;
  editorPanel(l, s, from, to);

  const ImVec2 mouse = io.MousePos;
  const bool on_panel = mouse.x >= from.x && mouse.x < to.x && mouse.y >= from.y && mouse.y < to.y;
  if (editor && ImGui::IsMouseClicked(0) && !on_panel && !ImGui::IsAnyItemActive()) {
    for (int i = CONTROLS - 1; i >= 0; i--) {
      if (!hit(l.box[i], mouse.x, mouse.y))
        continue;
      picked = i;
      dragging = true;
      moved = false;
      grip = ImVec2(l.box[i].x - mouse.x, l.box[i].y - mouse.y);
      break;
    }
  }
  if (dragging && picked >= 0) {
    if (ImGui::IsMouseDown(0)) {
      const ImVec2 start = io.MouseClickedPos[0];
      moved = moved || std::hypot(mouse.x - start.x, mouse.y - start.y) > 8.0f;
      if (moved) {
        const Box &b = l.box[picked];
        float x = std::clamp(mouse.x + grip.x, s.x + std::min(b.w, s.w) * 0.5f, s.x + s.w - std::min(b.w, s.w) * 0.5f);
        float y = std::clamp(mouse.y + grip.y, s.y + std::min(b.h, s.h) * 0.5f, s.y + s.h - std::min(b.h, s.h) * 0.5f);
        if (x > from.x && x < to.x && y > from.y && y < to.y)
          y = y < (from.y + to.y) * 0.5f ? from.y : to.y;
        g_ui.place[side][picked].x = (x - s.x) / s.w;
        g_ui.place[side][picked].y = (y - s.y) / s.h;
        l = layout(win);
      }
    } else {
      dragging = false;
      Setting_save();
    }
  }
  for (int i = 0; i < CONTROLS; i++) {
    const Box &b = l.box[i];
    picture(dl, i, b, "", idleAlpha());
    if (i == picked)
      dl->AddRect(ImVec2(b.x - b.w * 0.55f, b.y - b.h * 0.55f), ImVec2(b.x + b.w * 0.55f, b.y + b.h * 0.55f),
                  UI_Accent(1.0f), 10.0f, 0, 3.0f);
  }
  ImGui::End();
}

void free_art() {
  for (auto &entry : arts)
    if (entry.second.texture)
      Video_deleteImage(entry.second.texture);
  arts.clear();
  art_theme = -1;
}

}
