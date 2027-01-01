#include "UI.h"
#include "../ARCHIVE/Archive.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#include "../Video/Video.h"
#include "../Video/Shaders.h"
#include "AppState.h"
#include "GameUI.h"
#include "SavesTab.h"
#include "SettingsTab.h"
#include "Fonts.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_keycode.h>
#include <algorithm>
#include <cmath>
#include <cstdio>   
#include <cctype>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#ifdef LEARNBOY_MOBILE
#include "DataDir.h"
#include "imgui_internal.h"
#include "../../PLATFORM/Mobile.h"
#endif

static SDL_Window* ui_window = nullptr;
static const char *launcher_banner = nullptr;

static ImVec4 accent_color = ImVec4(1.0f, 0.82f, 0.15f, 1.0f);
static float screen_scale = 1.0f;
static bool launcher_can_resume = false;
static bool launcher_back = false;

static float layoutScale() { return g_ui.font_size * screen_scale / 13.0f; }

float UI_px(float v) { return std::floor(v * layoutScale()); }

#ifndef LEARNBOY_MOBILE
static float softPx(float v) { return std::floor(v * (layoutScale() + screen_scale) * 0.5f); }
#endif

int UI_MenuHeight() {
  return std::max(24, (int)std::ceil(g_ui.font_size * screen_scale) + 2 * (int)UI_px(3));
}

int UI_LinkLabelHeight() { return std::max(22, (int)std::ceil(g_ui.font_size * screen_scale) + 9); }

static ImU32 accentU32(float aleph) {
  return ImGui::ColorConvertFloat4ToU32(
      ImVec4(accent_color.x, accent_color.y, accent_color.z, aleph));
}

static void ApplyTheme() {
  accent_color = ImVec4(g_ui.accent[0], g_ui.accent[1], g_ui.accent[2], 1.0f);
  const ImVec4 accent = accent_color;
  ImGuiStyle& s = ImGui::GetStyle();
  s = ImGuiStyle();
  ImVec4* c = s.Colors;

  // shape: rounded like your mockup
  s.WindowRounding = 14.0f;
  s.FrameRounding  = 10.0f;
  s.WindowBorderSize = 1.0f;
  s.WindowPadding = ImVec2(16, 16);
  s.ChildRounding     = 14.0f;   
  s.PopupRounding     = 12.0f;   
  s.GrabRounding      = 10.0f;   
  s.ScrollbarRounding = 12.0f;
  s.TabRounding       = 10.0f;   
  s.PopupBorderSize   = 1.0f;    
  s.FramePadding      = ImVec2(10, 3);  
  s.ItemSpacing       = ImVec2(10, 6);   
  s.GrabMinSize       = 16.0f;

  // dark base
  c[ImGuiCol_WindowBg]      = ImVec4(0.07f, 0.07f, 0.08f, 0.96f);
  c[ImGuiCol_Border]        = ImVec4(accent.x, accent.y, accent.z, 0.55f);
  c[ImGuiCol_Text]          = ImVec4(g_ui.text[0], g_ui.text[1], g_ui.text[2], 1.0f);
  c[ImGuiCol_TitleBg]       = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);
  c[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.10f, 0.11f, 1.0f);

  // buttons (dark, glow-colored on hover)
  c[ImGuiCol_Button]        = ImVec4(0.14f, 0.14f, 0.15f, 1.0f);
  c[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.35f);
  c[ImGuiCol_ButtonActive] = ImVec4(accent.x, accent.y, accent.z, 0.60f);

  // menus, sliders, and combo boxes follows the accent
  c[ImGuiCol_Header]        = c[ImGuiCol_ButtonHovered];
  c[ImGuiCol_HeaderHovered] = c[ImGuiCol_ButtonHovered];
  c[ImGuiCol_HeaderActive]  = c[ImGuiCol_ButtonActive];
  c[ImGuiCol_CheckMark]     = accent;
  c[ImGuiCol_SliderGrab]    = accent;
  c[ImGuiCol_SliderGrabActive] = accent;
  c[ImGuiCol_PopupBg]          = ImVec4(0.09f, 0.09f, 0.10f, 0.98f);   
  c[ImGuiCol_MenuBarBg]        = ImVec4(0.08f, 0.08f, 0.09f, 1.0f);    
  c[ImGuiCol_FrameBg]          = ImVec4(0.14f, 0.14f, 0.15f, 1.0f);    
  c[ImGuiCol_FrameBgHovered]   = ImVec4(accent.x, accent.y, accent.z, 0.20f);   
  c[ImGuiCol_FrameBgActive]    = ImVec4(accent.x, accent.y, accent.z, 0.35f);   
  c[ImGuiCol_ScrollbarGrab]        = ImVec4(accent.x, accent.y, accent.z, 0.40f);   
  c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(accent.x, accent.y, accent.z, 0.65f);   
  c[ImGuiCol_ScrollbarGrabActive]  = ImVec4(accent.x, accent.y, accent.z, 0.85f);   
  c[ImGuiCol_Separator]        = ImVec4(1.0f, 1.0f, 1.0f, 0.08f);

#ifdef LEARNBOY_MOBILE
  s.FramePadding = ImVec2(12, 8);
  s.ItemSpacing = ImVec2(10, 8);
  s.ScrollbarSize = 0.0f;
  s.GrabMinSize = 22.0f;
#endif
  s.ScaleAllSizes(layoutScale());
  s.FontSizeBase = (float)g_ui.font_size;
  s.FontScaleDpi = screen_scale;
}

void UI_refreshLook() {
  static std::string applied;
  const float shown = SDL_GetWindowDisplayScale(ui_window), density = SDL_GetWindowPixelDensity(ui_window);
  screen_scale = shown > 0 && density > 0 ? std::clamp(shown / density, 0.75f, 4.0f) : 1.0f;
  std::string wanted = g_ui.font + '|' + std::to_string(g_ui.font_size) + '|' + std::to_string(screen_scale);
  for (int i = 0; i < 3; i++)
    wanted += '|' + std::to_string(g_ui.text[i]) + '|' + std::to_string(g_ui.accent[i]);
  if (wanted == applied)
    return;
  applied = wanted;
  Fonts_use(g_ui.font, g_ui.font_size * screen_scale);
  ApplyTheme();
}

UI_SliderResult UI_slider(const char *name, int *value, int low, int high, const char *unit, float width) {
  UI_SliderResult result;
  ImGui::PushID(name);
  ImGui::TextUnformatted(name);
  ImGui::SameLine();
  ImGui::TextColored(accent_color, "%d%s", *value, unit);
  ImGui::SetNextItemWidth(width);
#ifdef LEARNBOY_MOBILE
  static ImGuiID held = 0;
  static double held_at = 0;
  static int before = 0;
  const int was = *value;
#endif
  result.changed = ImGui::SliderInt("##slider", value, low, high, "");
  result.released = ImGui::IsItemDeactivatedAfterEdit();
#ifdef LEARNBOY_MOBILE
  if (ImGui::IsItemActivated()) {
    held = ImGui::GetItemID();
    held_at = ImGui::GetIO().MouseClickedTime[0];
    before = was;
  } else if (held == ImGui::GetItemID() && mobile::scrolled(held_at)) {
    *value = before;
    result.changed = result.released = true;
    held = 0;
  }
#endif
  ImGui::PopID();
  return result;
}

static void drawGlow(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding) {
  for (int i = 1; i <= 8; i++) {
    float grow  = i * 1.5f;
    float alpha = 0.30f * (1.0f - i / 9.0f);
    dl->AddRect(ImVec2(a.x - grow, a.y - grow), ImVec2(b.x + grow, b.y + grow),
                accentU32(alpha), rounding + grow, 0, 2.0f);
  }
}

ImU32 UI_Accent(float alpha) { return accentU32(alpha); }
void UI_DrawGlow(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding) {
  drawGlow(dl, a, b, rounding);
}

struct GameEntry {
  std::string name;
  std::string path;
};

static std::string rom_dir = "src/ROM/games";
static std::vector<GameEntry> games;          
static std::string launch_path;

static void scanRoms() {
  games.clear();
  std::error_code ec;   // so a missing folder doesn't crash us
  for (const auto& entry : std::filesystem::directory_iterator(rom_dir, ec)) {
    if (!entry.is_regular_file()) continue;
    std::string ext = entry.path().extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c){ return (char)std::tolower(c); });
    if (ext == ".gb" || ext == ".gbc" ||
        (archive::is_archive(entry.path().string()) && archive::has_rom(entry.path().string())))
      games.push_back({entry.path().stem().string(), entry.path().string()});
  }
  std::sort(games.begin(), games.end(),
            [](const GameEntry& a, const GameEntry& b){ return a.name < b.name; });
}

// widgets

enum class Tab { Games, Sav, Shaders, Settings };
static Tab current_tab = Tab::Games;

// A sidebar button. The active one gets a colored fill, border and glow.
#ifndef LEARNBOY_MOBILE
static bool sidebarButton(const char* label, bool active, float width){
  if (active) ImGui::PushStyleColor(ImGuiCol_Button,
      ImVec4(accent_color.x, accent_color.y, accent_color.z, 0.18f));
  bool clicked = ImGui::Button(label, ImVec2(width, UI_px(48)));
  if (active) ImGui::PopStyleColor();

  if (active) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    drawGlow(dl, a, b, 10.0f);
    dl->AddRect(a, b, accentU32(0.95f), 10.0f, 0, 2.0f);
  }
  return clicked;
}
#endif

// Bar showing the folder we are scanning

#ifndef LEARNBOY_MOBILE
static void drawPathBar(float width){
  const float h = UI_px(42);
  ImVec2 pos = ImGui::GetCursorScreenPos();
  ImVec2 end(pos.x + width, pos.y + h);
  ImDrawList* dl = ImGui::GetWindowDrawList();
  dl->AddRectFilled(pos, end, IM_COL32(24, 24, 27, 255), 12.0f);
  dl->AddRect(pos, end, accentU32(0.60f), 12.0f, 0, 1.5f);
  char count[32];
  std::snprintf(count, sizeof(count), "%d game%s", (int)games.size(),
                games.size() == 1 ? "" : "s");
  const ImVec2 cs = ImGui::CalcTextSize(count);
  dl->AddText(ImVec2(end.x - cs.x - 16, pos.y + (h - cs.y) * 0.5f), accentU32(0.95f), count); 
  dl->PushClipRect(pos, ImVec2(end.x - cs.x - 28, end.y), true);
  dl->AddText(
      ImVec2(pos.x + 16, pos.y + (h - ImGui::GetTextLineHeight()) * 0.5f),
      ImGui::GetColorU32(ImGuiCol_Text), rom_dir.c_str());
  dl->PopClipRect();  
  ImGui::Dummy(ImVec2(width, h));   
}
#endif

static bool drawGameCard(const GameEntry& g, ImVec2 size){
  ImVec2 pos = ImGui::GetCursorScreenPos();
  ImVec2 end(pos.x + size.x, pos.y + size.y);

  ImGui::PushID(g.path.c_str());
  bool clicked = ImGui::InvisibleButton("card", size);   // invisible = we draw it ourselves
  ImGui::PopID();
  bool hovered = ImGui::IsItemHovered();
#ifdef LEARNBOY_MOBILE
  const ImVec2 dragged = ImGui::GetMouseDragDelta(0);
  if (dragged.x != 0.0f || dragged.y != 0.0f) clicked = false;
#endif
  if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const float r = 14.0f;
  const float name_h = UI_px(48);

  if (hovered) drawGlow(dl, pos, end, r);
  dl->AddRectFilled(pos, end, IM_COL32(28, 28, 31, 255), r);

  // cover placeholder: a color picked from the game's name
  float hue = (float)(std::hash<std::string>{}(g.name) % 360) / 360.0f;
  float cr, cg, cb;
  ImGui::ColorConvertHSVtoRGB(hue, 0.45f, 0.55f, cr, cg, cb);
  dl->AddRectFilled(ImVec2(pos.x + 6, pos.y + 6), ImVec2(end.x - 6, end.y - name_h),
                    ImGui::ColorConvertFloat4ToU32(ImVec4(cr, cg, cb, 1.0f)),
                    r - 4.0f, ImDrawFlags_RoundCornersTop);

  // name at the bottom (clipped so long names don't spill out)
  ImVec2 clip_a(pos.x + 10, end.y - name_h), clip_b(end.x - 10, end.y);
  dl->PushClipRect(clip_a, clip_b, true);
  dl->AddText(ImVec2(clip_a.x, clip_a.y + (name_h - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::GetColorU32(ImGuiCol_Text), g.name.c_str());
  dl->PopClipRect();

  dl->AddRect(pos, end, hovered ? accentU32(0.95f) : IM_COL32(60, 60, 66, 255),
              r, 0, hovered ? 2.0f : 1.0f);
  return clicked;
}


static void drawContent(float cw) {
  if (current_tab != Tab::Sav) {
#ifdef LEARNBOY_MOBILE
    if (current_tab == Tab::Games) {
      const float half = std::floor((cw - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
      if (ImGui::Button("Add folder", ImVec2(half, UI_px(42))))
        Dialog_open(Pick::RomFolder, ui_window);
      ImGui::SameLine();
      if (ImGui::Button("Add files", ImVec2(half, UI_px(42))))
        Dialog_open(Pick::RomFiles, ui_window);
    }
#else
    const float find = std::max(UI_px(130), ImGui::CalcTextSize("File location").x + UI_px(24));
    drawPathBar(cw - find - UI_px(20));
    ImGui::SameLine();
    if (ImGui::Button("File location", ImVec2(find, UI_px(42))))
      Dialog_open(Pick::RomFolder, ui_window, rom_dir);
#endif
    ImGui::Dummy(ImVec2(0, 10));
  }
  if (current_tab == Tab::Games) {
    if (games.empty())
#ifdef LEARNBOY_MOBILE
      ImGui::TextWrapped("No games yet. Tap Add folder to take every game in a folder, or Add files to pick them.");
    const float gap = UI_px(12);
    const int cols = std::max(2, (int)((cw + gap) / (UI_px(130) + gap)));
    const float side = std::floor((cw - (cols - 1) * gap) / cols);
    const ImVec2 card(side, std::floor(side * 1.15f));
#else
      ImGui::TextWrapped("No .gb, .gbc, .zip or .7z games found in that folder.");

    const ImVec2 card(softPx(180), softPx(230));
    const float gap = UI_px(18);
    int cols = (int)((cw + gap) / (card.x + gap));
    if (cols < 1) cols = 1;
#endif

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
    for (int i = 0; i < (int)games.size(); i++) {
      if (i % cols != 0) ImGui::SameLine();
      if (drawGameCard(games[i], card))
        launch_path = games[i].path;
    }
    ImGui::PopStyleVar();
  }else if (current_tab == Tab::Settings) {
    SettingsTab_draw(ui_window, cw);
  } else if (current_tab == Tab::Shaders) {
    for (int i = 0; i < SHADER_COUNT; i++)
      if (ImGui::RadioButton(SHADER_NAMES[i], &g_ui.shader, i)) Setting_save();
  } else {
    SavesTab_draw(ui_window, cw);
  }
}

// screen
static void DrawLauncherUI() {
#ifdef LEARNBOY_MOBILE
  const SDL_FRect safe = mobile::safe_area(ui_window);
  ImGui::SetNextWindowPos(ImVec2(safe.x, safe.y));
  ImGui::SetNextWindowSize(ImVec2(safe.w, safe.h));
  ImGui::Begin("Launcher", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
               ImGuiWindowFlags_NoSavedSettings);
  if (launcher_banner) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(accent_color, "%s", launcher_banner);
    ImGui::PopTextWrapPos();
  }
  const char* labels[] = { "Games", "Sav", "Shaders", "Settings" };
  const mobile::Icon icons[] = { mobile::Icon::Games, mobile::Icon::Save, mobile::Icon::Sparkle, mobile::Icon::Gear };
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const float tab = std::floor((ImGui::GetContentRegionAvail().x - 3 * gap) / 4);
  for (int i = 0; i < 4; i++) {
    if (i) ImGui::SameLine();
    if (mobile::tile(icons[i], labels[i], tab, UI_px(64), (int)current_tab == i)) {
      current_tab = (Tab)i;
      SettingsTab_cancel();
    }
  }
  if (launcher_can_resume && ImGui::Button("Back to game", ImVec2(-1, 0))) launcher_back = true;
  ImGui::Dummy(ImVec2(0, UI_px(4)));
  ImGui::BeginChild("content", ImVec2(0, 0));
  drawContent(ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize);
  mobile::drag_scroll();
  ImGui::EndChild();
  ImGui::End();
}
#else
  const float margin = 14.0f;
  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(margin, margin));   
  ImGui::SetNextWindowSize(ImVec2(ds.x - 2 * margin, ds.y - 2 * margin));   
  drawGlow(ImGui::GetBackgroundDrawList(), ImVec2(margin, margin),   
           ImVec2(ds.x - margin, ds.y - margin), 14.0f);
  ImGui::Begin("Launcher", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
               ImGuiWindowFlags_NoSavedSettings);

  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.09f, 0.09f, 0.10f, 1.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 14.0f);
  ImGui::BeginChild("sidebar", ImVec2(softPx(230), 0));
  ImGui::Dummy(ImVec2(0, 8));
  ImGui::Indent(UI_px(16));
  ImGui::Text("LearnBoy");
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + softPx(200));
  ImGui::TextDisabled("Game Boy Color Emulator");
  ImGui::PopTextWrapPos();
  if (launcher_banner) {
    ImGui::Dummy(ImVec2(0, 6));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + softPx(196));
    ImGui::TextColored(accent_color, "%s", launcher_banner);
    ImGui::PopTextWrapPos();
  }
  ImGui::Dummy(ImVec2(0, 10));
  
  const float bw = ImGui::GetContentRegionAvail().x - UI_px(16);   // button width
  const char* labels[] = { "Games", "Sav", "Shaders", "Settings" };
  for (int i = 0; i < 4; i++) {
    if (sidebarButton(labels[i], (int)current_tab == i, bw)) {
      current_tab = (Tab)i;
      SettingsTab_cancel();
    }
    ImGui::Dummy(ImVec2(0, 4));
  }
  if (launcher_can_resume) {
    ImGui::Dummy(ImVec2(0, UI_px(12)));
    if (ImGui::Button("Back to game", ImVec2(bw, 0))) launcher_back = true;
  }
  ImGui::Unindent(UI_px(16));
  ImGui::EndChild();
  ImGui::PopStyleVar();
  ImGui::PopStyleColor();

  ImGui::SameLine();
  ImGui::BeginChild("content", ImVec2(0, 0));
  ImGui::Indent(UI_px(16));
  const float cw = ImGui::GetContentRegionAvail().x - UI_px(16);
  drawContent(cw);
  ImGui::Unindent(UI_px(16));
  ImGui::EndChild();

  ImGui::End();
}
#endif

void UI_init(SDL_Window* window) {
  ui_window = window;
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImGui::GetIO().IniFilename = nullptr;
  Setting_load();           
#ifdef LEARNBOY_MOBILE
  g_ui.rom_dir = (DataDir() / "ROMS").string();
  std::error_code made;
  std::filesystem::create_directories(g_ui.rom_dir, made);
  ImGui::GetIO().MouseDragThreshold = 24.0f;
#endif
  rom_dir = g_ui.rom_dir;
  ImGui_ImplSDL3_InitForOpenGL(window, SDL_GL_GetCurrentContext());
#ifdef LEARNBOY_MOBILE
  ImGui_ImplOpenGL3_Init("#version 300 es");
#else
  ImGui_ImplOpenGL3_Init("#version 330 core");
#endif
  UI_refreshLook();
}

void UI_ShutDown() {
  if (ImGui::GetCurrentContext()) {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
  }
}

std::string UIRunLauncher(bool canResume, const char *banner, bool settings) {
  launcher_banner = banner;
  launcher_can_resume = canResume;
  launcher_back = false;
  current_tab = settings ? Tab::Settings : Tab::Games;
  SettingsTab_cancel();
#ifdef LEARNBOY_MOBILE
  mobile::close_editor();
#endif
  scanRoms();
  while (true) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
      if (SettingsTab_event(e)) continue;
      ImGui_ImplSDL3_ProcessEvent(&e);
      UI_HandleHotkeys(e, ui_window);
      if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
        return ""; // window closed
      if (canResume &&e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE)
	return UI_RESUME;
#ifdef LEARNBOY_MOBILE
      if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_AC_BACK) {
        if (ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel))
          ImGui::ClosePopupToLevel(0, false);
        else if (!mobile::editing())
          return canResume ? UI_RESUME : "";
        else
          mobile::close_editor();
      }
#endif
    }
    std::string picked;
    const Pick what = Dialog_poll(picked);
    if (what == Pick::Rom) launch_path = picked;
    else if (what == Pick::ListImport || what == Pick::ListExport) SavesTab_picked(what, picked);
    else if (what == Pick::Font) SettingsTab_fontPicked(picked);
    else if (what == Pick::RomFolder || what == Pick::RomFiles) {
      rom_dir = g_ui.rom_dir = std::filesystem::path(picked).string();
      Setting_save();
      scanRoms();
    }
    UI_refreshLook();
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
#ifdef LEARNBOY_MOBILE
    if (mobile::editing()) mobile::draw_editor(ui_window);
    else
#endif
    DrawLauncherUI();
    ImGui::Render();

    Video_clear(10 / 255.0f, 10 / 255.0f, 12 / 255.0f);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    SDL_GL_SwapWindow(ui_window);

    if (launcher_back) return UI_RESUME;
    if (!launch_path.empty()) {
      const std::string path = launch_path;
      launch_path.clear();
      return path;                          // a game was clicked
    }
    SDL_Delay(16);   // ~60 fps, so we don't burn the CPU
  }
}

void UI_LauncherSize(int* w, int* h) {                                      
  *w = UI_LAUNCHER_W;                                                       
  *h = UI_LAUNCHER_H;                                                       
  SDL_Rect r;                                                               
  if (SDL_GetDisplayUsableBounds(SDL_GetPrimaryDisplay(), &r)) { 
    const float grow = std::max(1.0f, layoutScale());
    *w = std::max(640, std::min((int)(UI_LAUNCHER_W * grow), r.w * 90 / 100));
    *h = std::max(480, std::min((int)(UI_LAUNCHER_H * grow), r.h * 85 / 100));
  }                                                                         
}                                                                           
bool UI_IsFullscreen(SDL_Window* win) {                                      
  return (SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN) != 0;             
}                                                                            
void UI_ToggleFullscreen(SDL_Window* win) {                                  
  SDL_SetWindowFullscreen(win, !UI_IsFullscreen(win));                       
}

bool UI_HandleHotkeys(const SDL_Event& e, SDL_Window* win) {                 
  if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_F11) {   
    UI_ToggleFullscreen(win);                                                
    return true;                                                             
  }                                                                         
  return false;                                                              
}                 
