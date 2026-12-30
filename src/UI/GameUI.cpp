#include "GameUI.h"
#include "AppState.h"
#include "UI.h"
#include "../HEART/speed.h"
#include "../CORE/GameBoyColor.h"
#include "../SAVES/SaveStore.h"
#include "CheatWin.h"
#include "LinkWindow.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#include "../Video/Video.h"
#include "../Video/Shaders.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
static constexpr int W = 160, H = 144;
static std::string status;

static std::string toast;
static bool toast_error = false;
static uint64_t toast_until = 0;

static void showToast(const std::string &text, bool error = false) {
  toast = text;
  toast_error = error;
  toast_until = SDL_GetTicks() + (error ? 5000 : 2500);
}


static void overlayLabel(const std::string &text, ImVec2 anchor, ImVec2 pivot, ImU32 border) {
  ImDrawList *dl = ImGui::GetForegroundDrawList();
  const float wrap = ImGui::GetIO().DisplaySize.x - 48.0f;
  const ImVec2 ts = ImGui::CalcTextSize(text.c_str(), nullptr, false, wrap);
  const ImVec2 pad(14, 8), size(ts.x + 2 * pad.x, ts.y + 2 * pad.y);
  const ImVec2 a(anchor.x - size.x * pivot.x, anchor.y - size.y * pivot.y), b(a.x + size.x, a.y + size.y);
  dl->AddRectFilled(a, b, IM_COL32(18, 18, 20, 235), 10.0f);
  dl->AddRect(a, b, border, 10.0f, 0, 1.5f);
  dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(a.x + pad.x, a.y + pad.y),
              ImGui::GetColorU32(ImGuiCol_Text), text.c_str(), nullptr, wrap);
}


static void drawOverlays(int speedPercent, bool menuShown) {
  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  if (!menuShown && speedPercent != speed::kNormal) 
    overlayLabel(speed::badge(speedPercent), ImVec2(ds.x - 10, 10), ImVec2(1.0f, 0.0f), UI_Accent(0.9f));
  if (SDL_GetTicks() < toast_until)
    overlayLabel(toast, ImVec2(ds.x * 0.5f, ds.y - 16), ImVec2(0.5f, 1.0f),
                 toast_error ? IM_COL32(230, 90, 80, 255) : UI_Accent(0.9f));
}

static CheatWindow cheats_window;

static SDL_FRect linkedCell(SDL_Window *win, float top, int i, int n) {
  int ow = 0, oh = 0;
  SDL_GetWindowSizeInPixels(win, &ow, &oh);
  const float w = ow / 2.0f, h = (oh - top) / (n > 2 ? 2.0f : 1.0f);
  return {(i % 2) * w, top + (i / 2) * h, w, h};
}

static SDL_FRect linkedPicture(const SDL_FRect &cell, float px) {
  const float pad = UI_LINK_PAD * px, label = UI_LinkLabelHeight() * px;
  const SDL_FRect a = {cell.x + pad, cell.y + label, cell.w - 2 * pad, cell.h - label - pad};
  if (g_ui.scale == 2)
    return a;
  float k = std::min(a.w / W, a.h / H);
  if (g_ui.scale == 0)
    k = std::max(1.0f, std::floor(k));
  return {std::floor(a.x + (a.w - W * k) / 2), std::floor(a.y + (a.h - H * k) / 2), W * k, H * k};
}

static void linkedOverlay(SDL_Window *win, float top, const GameUIScreens &screens, GameUIResult &out) {
  const float px = ImGui::GetIO().DisplayFramebufferScale.x;
  const int n = (int)screens.list.size();
  ImDrawList *dl = ImGui::GetBackgroundDrawList();
  const ImVec2 mouse = ImGui::GetIO().MousePos;
  const bool clicked = ImGui::IsMouseClicked(0) && !ImGui::GetIO().WantCaptureMouse;
  for (int i = 0; i < n; i++) {
    const SDL_FRect cell = linkedCell(win, top * px, i, n);
    const SDL_FRect pic = linkedPicture(cell, px);
    const ImVec2 a(pic.x / px, pic.y / px), b((pic.x + pic.w) / px, (pic.y + pic.h) / px);
    const bool on = i == screens.active;
    const ImU32 color = on ? UI_Accent(1.0f) : IM_COL32(90, 90, 96, 255);
    dl->AddRect(ImVec2(a.x - 3, a.y - 3), ImVec2(b.x + 3, b.y + 3), color, 0.0f, 0, on ? 3.0f : 1.0f);
    dl->PushClipRect(ImVec2(a.x, a.y - UI_LinkLabelHeight()), ImVec2(b.x, a.y - 4), true);
    dl->AddText(ImVec2(a.x, a.y - UI_LinkLabelHeight() + 2), on ? color : IM_COL32(170, 170, 175, 255),
                screens.list[(size_t)i].label.c_str());
    dl->PopClipRect();
    if (clicked && mouse.x * px >= cell.x && mouse.x * px < cell.x + cell.w &&
        mouse.y * px >= cell.y && mouse.y * px < cell.y + cell.h)
      out.link_select = i;
  }
}

static void drawLinked(SDL_Window *win, float top, const GameUIScreens &screens) {
  const float px = ImGui::GetIO().DisplayFramebufferScale.x;
  const int n = (int)screens.list.size();
  for (int i = 0; i < n; i++) {
    const SDL_FRect r = linkedPicture(linkedCell(win, top * px, i, n), px);
    Video_drawGame(screens.list[(size_t)i].pixels, r.x, r.y, r.w, r.h, g_ui.shader, g_ui.bright);
  }
}

static void drawGame(SDL_Window* win, const uint32_t* pixels, int top) {
  int ow = 0, oh = 0;
  SDL_GetWindowSizeInPixels(win, &ow, &oh);
  auto show = [&](const SDL_FRect& r) {
    Video_drawGame(pixels, r.x, r.y, r.w, r.h, g_ui.shader, g_ui.bright);
  };
  if (g_ui.scale != 0) {   
    const float aw = (float)ow, ah = (float)(oh - top);  
    SDL_FRect d;   
    if (g_ui.scale == 2) {   
      d = {0.0f, (float)top, aw, ah};  
    } else {   
      const float k = std::min(aw / W, ah / H);   
      d = {(aw - W * k) / 2, top + (ah - H * k) / 2, W * k, H * k};   
    }   
    show(d);   
    return;   
  }
  const int s = std::max(1, std::min(ow / W, (oh - top) / H));   
  const SDL_FRect dst = {(float)((ow - W * s) / 2), (float)(top + (oh - top - H * s) / 2),
                         (float)(W * s), (float)(H * s)};
  show(dst);
}

static std::string dialog_save;

static void exportSave(GameBoyColor &gb, const std::string &to) {
  if (!gb.saves || gb.cart.SavePath() != dialog_save)
    status = "The game changed, nothing was exported";
  else if (!gb.cart.sav_ram())
    status = "Could not write the save, nothing was exported";
  else
    gb.saves->export_to(gb.cart.SavePath(), to, status);
  showToast(status);
}

static bool importSave(GameBoyColor &gb, const std::string &from) {
  bool done = false;
  if (!gb.saves || gb.cart.SavePath() != dialog_save)
    status = "The game changed, nothing was imported";
  else if (!gb.cart.sav_ram())
    status = "Could not write the current save, nothing was imported";
  else
    done = gb.saves->import(gb.cart.SavePath(), from, status);
  if (done)
    gb.cart.Unload();
  showToast(status, !done);
  return done;
}

static void menuBar(SDL_Window* win, GameBoyColor& gb, int speedPercent, const GameUIScreens &screens,
                    GameUIResult& out) {
  Cartridge& cart = gb.cart;
  if (!ImGui::BeginMainMenuBar()) return;
  if (ImGui::BeginMenu("File")) {
    if (ImGui::MenuItem("Open ROM...")) Dialog_open(Pick::Rom, win, g_ui.rom_dir);
    if (ImGui::MenuItem("Change game")) out.library = true;
    ImGui::Separator();
    const fs::path beside = fs::path(gb.rom_path()).parent_path() / fs::path(cart.SavePath()).filename();
    if (ImGui::MenuItem("Import save...", nullptr, false, cart.has_battery())) {
      dialog_save = cart.SavePath();
      Dialog_open(Pick::ImportSave, win, beside.string());
    }
    if (ImGui::MenuItem("Export save...", nullptr, false, cart.has_battery())) {
      dialog_save = cart.SavePath();
      Dialog_open(Pick::ExportSave, win, beside.string());
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Quit")) out.quit = true;
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Tools")) {
    if (ImGui::MenuItem("Save state...")) StateMenu_open(StateMenuMode::Save);
    if (ImGui::MenuItem("Load state...")) StateMenu_open(StateMenuMode::Load);
    ImGui::Separator();
    if (screens.list.empty()) {
      if (ImGui::MenuItem("Linked state...")) out.link_add = true;
    } else if (ImGui::BeginMenu("Linked state")) {
      const bool room = (int)screens.list.size() < screens.max;
      if (ImGui::MenuItem("Add another game...", nullptr, false, room)) out.link_add = true;
      if (ImGui::MenuItem("Next player", "Tab")) out.link_next = true;
      if (ImGui::MenuItem("Close linked state")) out.link_close = true;
      ImGui::EndMenu();
    }
    if (screens.net && ImGui::MenuItem("Link with a friend...", nullptr, false, screens.list.empty()))
      LinkWindow_open();
    ImGui::Separator();
    if (ImGui::BeginMenu("Emulation Speed")) {
      for (const speed::Option &o : speed::kOptions) {
        if (ImGui::MenuItem(o.label, nullptr, speedPercent == o.percent) && speedPercent != o.percent) {
          out.speed = o.percent;
          showToast(std::string("Emulation speed ") + o.badge);
        }
      }
      ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Cheats...", nullptr, cheats_window.isOpen())) cheats_window.toggle(); 
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("View")) {
    if (ImGui::MenuItem("Fullscreen", "F11", UI_IsFullscreen(win))) UI_ToggleFullscreen(win);   
    if (ImGui::BeginMenu("Scaling")) {   
      const char* names[] = {"Sharp (whole steps)", "Fit (keeps the shape)", "Stretch (fills the screen)"}; 
      for (int i = 0; i < 3; i++)   
        if (ImGui::MenuItem(names[i], nullptr, g_ui.scale == i)) { g_ui.scale = i; Setting_save(); }
      ImGui::EndMenu();  
    }
    int bright_pct = (int)std::lround(g_ui.bright * 100.0f);
    UI_SliderResult slid = UI_slider("Brightness", &bright_pct, 50, 150, "%", UI_px(170));
    if (slid.changed) g_ui.bright = bright_pct / 100.0f;
    if (slid.released) Setting_save();
    slid = UI_slider("Volume", &g_ui.volume, 0, 100, "%", UI_px(170));
    if (slid.changed) gb.apu.set_volume(g_ui.volume / 100.0f);
    if (slid.released) Setting_save();
    if (ImGui::BeginMenu("Shaders")) {
      for (int i = 0; i < SHADER_COUNT; i++)
        if (ImGui::MenuItem(SHADER_NAMES[i], nullptr, g_ui.shader == i)) { g_ui.shader = i; Setting_save(); }
      ImGui::EndMenu();
    }
    ImGui::Separator();
    if (ImGui::MenuItem("Settings...")) out.settings = true;
    ImGui::EndMenu();
  }
  if (!status.empty())
    ImGui::TextDisabled("%s", status.c_str());
  const std::string current = std::string("Speed ") + speed::badge(speedPercent);
  ImGui::SameLine();
  const float right = ImGui::GetIO().DisplaySize.x - ImGui::CalcTextSize(current.c_str()).x - 14;
  if (right >= ImGui::GetCursorScreenPos().x) {
    ImGui::SetCursorScreenPos(ImVec2(right, ImGui::GetCursorScreenPos().y));
    if (speedPercent == speed::kNormal) ImGui::TextDisabled("%s", current.c_str());
    else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(UI_Accent(1.0f)), "%s", current.c_str());
  }
  ImGui::EndMainMenuBar();
}

GameUIResult GameUI_frame(SDL_Window *win, const uint32_t *pixels, GameBoyColor &gb,
                          const std::string &rom, int speedPercent, const GameUIScreens &screens) {
  CheatManager &cheats = gb.cheats;
  GameUIResult out;
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    ImGui_ImplSDL3_ProcessEvent(&e);
    UI_HandleHotkeys(e, win);
    if (!screens.list.empty() && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_TAB &&
        !(e.key.mod & SDL_KMOD_ALT) && !ImGui::GetIO().WantTextInput && !StateMenu_isOpen())
      out.link_next = true;
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) out.quit = true;
  }
  std::string path;
  switch (Dialog_poll(path)) {
  case Pick::Rom: out.load = path; break;
  case Pick::ImportSave: if (importSave(gb, path)) out.load = rom; break;
  case Pick::ExportSave: exportSave(gb, path); break;
  default: break;
  }

  if (speedPercent > speed::kNormal && !StateMenu_isOpen() && out.load.empty()) {
    constexpr uint64_t kDrawPeriod = 1000000000ull / 60;
    static uint64_t next_draw = 0;
    const uint64_t now = SDL_GetTicksNS();
    if (now < next_draw) {
      out.typing = ImGui::GetIO().WantTextInput;
      return out;
    }
    next_draw = now > next_draw + kDrawPeriod ? now + kDrawPeriod : next_draw + kDrawPeriod;
  }

  UI_refreshLook();
  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  const bool fs = UI_IsFullscreen(win);
  const int top = fs ? 0 : (int)ImGui::GetFrameHeight();
  const float mouse_y = ImGui::GetIO().MousePos.y;
  const bool showMenu =
      !fs || (mouse_y >= 0 && mouse_y < 40) ||
      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId |
                                      ImGuiPopupFlags_AnyPopupLevel);
  if (showMenu) menuBar(win, gb, speedPercent, screens, out);
  if (!screens.list.empty()) linkedOverlay(win, (float)top, screens, out);
  out.state = StateMenu_draw(gb, gb.state_path());
  drawOverlays(speedPercent, showMenu);
  cheats_window.draw(cheats, std::filesystem::path(rom).stem().string()); 
  if (screens.net) LinkWindow_draw(*screens.net);
  out.typing = ImGui::GetIO().WantTextInput || cheats_window.HasFocus();
  ImGui::Render();

  Video_clear(0.0f, 0.0f, 0.0f);
  if (screens.list.empty()) drawGame(win, pixels, top);
  else drawLinked(win, (float)top, screens);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  SDL_GL_SwapWindow(win);
  return out;
}

bool GameUI_paused() { return StateMenu_isOpen(); }

void GameUI_message(const std::string &text, bool error) { showToast(text, error); }

void GameUI_stateResult(const StateRequest &request, bool ok, const std::string &message) {
  showToast(message, !ok);
  if (!ok || request.kind == StateRequest::Erase)
    StateMenu_refresh(); 
  else
    StateMenu_close(); 
}

void GameUI_reset() {
  StateMenu_close();
  toast_until = 0;
}

void GameUI_shutdown() { StateMenu_shutdown(); }
