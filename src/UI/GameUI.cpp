#include "GameUI.h"
#include "AppState.h"
#include "../Cartridge/Cartridge.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
static constexpr int W = 160, H = 144;
static std::string status;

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
    ImGui::SliderFloat("Brightness", &g_ui.bright, 0.5f, 1.5f, "%.2f");
    if (ImGui::IsItemDeactivatedAfterEdit()) Setting_save();
    ImGui::MenuItem("Shaders (to be added soon)", nullptr, false, false);
    ImGui::EndMenu();
  }
  if (!status.empty()) ImGui::TextDisabled("%s", status.c_str());
  ImGui::EndMainMenuBar();
}

GameUIResult GameUI_frame(SDL_Window* win, SDL_Renderer* ren, SDL_Texture* tex,
                          const uint32_t* pixels, Cartridge& cart, const std::string& rom) {
  GameUIResult out;
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    ImGui_ImplSDL3_ProcessEvent(&e);
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) out.quit = true;
  }
  std::string path;
  switch (Dialog_poll(path)) {
  case Pick::Rom: out.load = path; break;
  case Pick::ImportSave: if (importSave(cart, path)) out.load = rom; break;
  case Pick::ExportSave: exportSave(cart, path); break;
  default: break;
  }

  ImGui_ImplSDLRenderer3_NewFrame();
  ImGui_ImplSDL3_NewFrame();
  ImGui::NewFrame();
  const int top = (int)ImGui::GetFrameHeight();   // height of the menu bar
  menuBar(win, cart, out);
  out.typing = ImGui::GetIO().WantTextInput;
  ImGui::Render();

  upload(tex, pixels);
  SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
  SDL_RenderClear(ren);
  drawGame(ren, tex, top);
  ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), ren);
  SDL_RenderPresent(ren);
  return out;
}
