#include "GameUI.h"
#include "AppState.h"
#include "UI.h"
#include "../HEART/speed.h"
#include "../APU/APU.h"
#include "../Cartridge/Cartridge.h"
#include "CheatWin.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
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
              IM_COL32(240, 240, 240, 255), text.c_str(), nullptr, wrap);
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

static void upload(SDL_Texture *tex, const uint32_t *in) {
  static uint32_t out[W * H];
  auto lit = [](int v) { return (uint32_t)std::min(255, (int)(v * g_ui.bright)); };
  for (int i = 0; i < W * H; i++) {
    int r = (in[i] >> 16) & 255, g = (in[i] >> 8) & 255, b = in[i] & 255;
    out[i] = 0xFF000000u | (lit(r) << 16) | (lit(g) << 8) | lit(b);
  }
  SDL_UpdateTexture(tex, nullptr, out, W * (int)sizeof(uint32_t));
}

static void drawGame(SDL_Renderer *ren, SDL_Texture *tex, int top) {
  int ow = 0, oh = 0;
  SDL_GetRenderOutputSize(ren, &ow, &oh);
  if (g_ui.scale != 0) {   
    const float aw = (float)ow, ah = (float)(oh - top);  
    SDL_FRect d;   
    if (g_ui.scale == 2) {   
      d = {0.0f, (float)top, aw, ah};  
    } else {   
      const float k = std::min(aw / W, ah / H);   
      d = {(aw - W * k) / 2, top + (ah - H * k) / 2, W * k, H * k};   
    }   
    SDL_RenderTexture(ren, tex, nullptr, &d);   
    return;   
  }
  const int s = std::max(1, std::min(ow / W, (oh - top) / H));   
  const SDL_FRect dst = {(float)((ow - W * s) / 2), (float)(top + (oh - top - H * s) / 2),
                         (float)(W * s), (float)(H * s)};
  SDL_RenderTexture(ren, tex, nullptr, &dst);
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

static void menuBar(SDL_Window* win, Cartridge& cart, int speedPercent, GameUIResult& out) {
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
    if (ImGui::MenuItem("Save state...")) StateMenu_open(StateMenuMode::Save);
    if (ImGui::MenuItem("Load state...")) StateMenu_open(StateMenuMode::Load);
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
    ImGui::SetNextItemWidth(170);   
    int bright_pct = (int)std::lround(g_ui.bright * 100.0f);   
    if (ImGui::SliderInt("Brightness", &bright_pct, 50, 150, "%d%%")) g_ui.bright = bright_pct / 100.0f;   
    if (ImGui::IsItemDeactivatedAfterEdit()) Setting_save();  
    ImGui::SetNextItemWidth(170);  
    if (ImGui::SliderInt("Volume", &g_ui.volume, 0, 100, "%d%%")) APU_SetVolume(g_ui.volume / 100.0f);  
    if (ImGui::IsItemDeactivatedAfterEdit()) Setting_save();
    ImGui::MenuItem("Shaders (to be added soon)", nullptr, false, false);
    ImGui::EndMenu();
  }
  if (!status.empty())
    ImGui::TextDisabled("%s", status.c_str());
  const std::string current = std::string("Speed ") + speed::badge(speedPercent);
  ImGui::SameLine();
  ImGui::SetCursorScreenPos(ImVec2(ImGui::GetIO().DisplaySize.x - ImGui::CalcTextSize(current.c_str()).x - 14,
                                   ImGui::GetCursorScreenPos().y));
  if (speedPercent == speed::kNormal) ImGui::TextDisabled("%s", current.c_str());
  else ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(UI_Accent(1.0f)), "%s", current.c_str());
  ImGui::EndMainMenuBar();
}

GameUIResult GameUI_frame(SDL_Window *win, SDL_Renderer *ren, SDL_Texture *tex,
                          const uint32_t *pixels, Cartridge &cart,
                          CheatManager &cheats,
                          const std::string& rom, int speedPercent) {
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

  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  const bool fs = UI_IsFullscreen(win);
  const int top = fs ? 0 : (int)ImGui::GetFrameHeight();
  const float mouse_y = ImGui::GetIO().MousePos.y;
  const bool showMenu =
      !fs || (mouse_y >= 0 && mouse_y < 40) ||
      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId |
                                      ImGuiPopupFlags_AnyPopupLevel);
  if (showMenu) menuBar(win, cart, speedPercent, out);
  out.state = StateMenu_draw(ren, cart, rom);
  drawOverlays(speedPercent, showMenu);
  cheats_window.draw(cheats, std::filesystem::path(rom).stem().string()); 
  out.typing = ImGui::GetIO().WantTextInput || cheats_window.HasFocus();
  ImGui::Render();

  upload(tex, pixels);
  SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
  SDL_RenderClear(ren);
  drawGame(ren, tex, top);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
  SDL_RenderPresent(ren);
  return out;
}

bool GameUI_paused() { return StateMenu_isOpen(); }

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
