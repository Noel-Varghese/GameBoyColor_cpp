#include "GameUI.h"
#include "AppState.h"
#include "UI.h"
#include "../APU/APU.h"
#include "../Cartridge/Cartridge.h"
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

static void exportSave(Cartridge &cart, const std::string &to) {
  cart.sav_ram();
  fs::path dest = to;
  if (!dest.has_extension()) dest += ".sav";
  std::error_code ec;
  fs::copy_file(cart.SavePath(), dest, fs::copy_options::overwrite_existing, ec);
  status = ec ? "Export failed: " + ec.message() : "Save exported";
}

static bool importSave(Cartridge& cart, const std::string& from) {
  std::error_code ec;
  const auto size = fs::file_size(from, ec);
  if (ec || size < cart.ram_size()) { status = "Not a valid save for this game"; return false; }
  const std::string sav = cart.SavePath();
  cart.sav_ram();
  fs::copy_file(sav, sav + ".bak", fs::copy_options::overwrite_existing, ec);   // backup
  cart.Unload();   // stops the reload writing the old RAM over the new file
  fs::copy_file(from, sav, fs::copy_options::overwrite_existing, ec);
  status = ec ? "Import failed: " + ec.message() : "Save imported";
  return true;
}

static void menuBar(SDL_Window* win, Cartridge& cart, GameUIResult& out) {
  if (!ImGui::BeginMainMenuBar()) return;
  if (ImGui::BeginMenu("File")) {
    if (ImGui::MenuItem("Open ROM...")) Dialog_open(Pick::Rom, win, g_ui.rom_dir);
    if (ImGui::MenuItem("Change game")) out.library = true;
    ImGui::Separator();
    if (ImGui::MenuItem("Import save...")) Dialog_open(Pick::ImportSave, win, cart.SavePath());
    if (ImGui::MenuItem("Export save...")) Dialog_open(Pick::ExportSave, win, cart.SavePath());
    ImGui::Separator();
    if (ImGui::MenuItem("Quit")) out.quit = true;
    ImGui::EndMenu();
  }
  if (ImGui::BeginMenu("Tools")) {
    ImGui::MenuItem("Cheats (to be added soon)", nullptr, false, false);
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
    ImGui::SetNextItemWidth(170);   
    int bright_pct = (int)std::lround(g_ui.bright * 100.0f);   
    if (ImGui::SliderInt("Brightness", &bright_pct, 50, 150, "%d%%")) g_ui.bright = bright_pct / 100.0f;   
    if (ImGui::IsItemDeactivatedAfterEdit()) Setting_save();  
    ImGui::SetNextItemWidth(170);  
    if (ImGui::SliderInt("Volume", &g_ui.volume, 0, 100, "%d%%")) APU_SetVolume(g_ui.volume / 100.0f);  
    if (ImGui::IsItemDeactivatedAfterEdit()) Setting_save();
    if (ImGui::BeginMenu("Shaders")) {
      for (int i = 0; i < SHADER_COUNT; i++)
        if (ImGui::MenuItem(SHADER_NAMES[i], nullptr, g_ui.shader == i)) { g_ui.shader = i; Setting_save(); }
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }
  if (!status.empty()) ImGui::TextDisabled("%s", status.c_str());
  ImGui::EndMainMenuBar();
}

GameUIResult GameUI_frame(SDL_Window* win, const uint32_t* pixels, Cartridge& cart, const std::string& rom) {
  GameUIResult out;
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    ImGui_ImplSDL3_ProcessEvent(&e);
    UI_HandleHotkeys(e, win);
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) out.quit = true;
  }
  std::string path;
  switch (Dialog_poll(path)) {
  case Pick::Rom: out.load = path; break;
  case Pick::ImportSave: if (importSave(cart, path)) out.load = rom; break;
  case Pick::ExportSave: exportSave(cart, path); break;
  default: break;
  }

  ImGui_ImplOpenGL3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  const bool fs = UI_IsFullscreen(win);
  const int top = fs ? 0 : (int)ImGui::GetFrameHeight();
  const float mouse_y = ImGui::GetIO().MousePos.y;
  const bool showMenu = !fs || (mouse_y >= 0 && mouse_y < 40) ||
      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel); 
  if (showMenu) menuBar(win, cart, out);
  out.typing = ImGui::GetIO().WantTextInput;
  ImGui::Render();

  Video_clear(0.0f, 0.0f, 0.0f);
  drawGame(win, pixels, top);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  SDL_GL_SwapWindow(win);
  return out;
}
