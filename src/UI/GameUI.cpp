#include "GameUI.h"
#include "AppState.h"
#include "UI.h"
#include "../HEART/speed.h"
#include "../CORE/GameBoyColor.h"
#include "../SAVES/SaveStore.h"
#include "CheatWin.h"
#include "LinkWindow.h"
#include "../LINK/NetLink.h"
#include "imgui.h"
#include "imgui_impl_sdl3.h"
#include "imgui_impl_opengl3.h"
#include "../Video/Video.h"
#include "../Video/Shaders.h"
#include <SDL3/SDL.h>
#include <cmath>
#include <algorithm>
#include <filesystem>

#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif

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
  if (SDL_GetTicks() < toast_until) {
#ifdef LEARNBOY_MOBILE
    const SDL_FRect area = mobile::screen_area(SDL_GL_GetCurrentWindow());
    const float low = area.y + area.h - 12;
#else
    const float low = ds.y - 16;
#endif
    overlayLabel(toast, ImVec2(ds.x * 0.5f, low), ImVec2(0.5f, 1.0f),
                 toast_error ? IM_COL32(230, 90, 80, 255) : UI_Accent(0.9f));
  }
}

static CheatWindow cheats_window;
#ifdef LEARNBOY_MOBILE
static bool buttons_shown = true;
static constexpr int kFastForward = 200;
enum class Page { Closed, Main, Speed, Screen, Shaders };
static Page page = Page::Closed;
static bool page_opened = false;
static bool page_pauses = true;
static bool choosing = false;

static bool oneAtATime() { return g_ui.link_view == 0; }

static void swapGame(const GameUIScreens &screens, GameUIResult &out) {
  if (screens.list.size() == 2)
    out.link_select = 1 - screens.active;
  else if (screens.list.size() > 2)
    choosing = true;
}

static void showPage(Page next) {
  page_opened = page == Page::Closed && next != Page::Closed;
  page = next;
}
#endif

static SDL_FRect gameArea(SDL_Window *win, float top) {
#ifdef LEARNBOY_MOBILE
  (void)top;
  return mobile::screen_area(win);
#else
  int ow = 0, oh = 0;
  SDL_GetWindowSizeInPixels(win, &ow, &oh);
  return {0.0f, top, (float)ow, (float)oh - top};
#endif
}

static SDL_FRect linkedCell(SDL_Window *win, float top, int i, int n) {
  SDL_FRect area = gameArea(win, top);
#ifdef LEARNBOY_MOBILE
  const float low = mobile::safe_area(win).y + UI_px(60);
  if (choosing && area.y < low) {
    area.h -= low - area.y;
    area.y = low;
  }
#endif
  const float w = area.w / 2.0f, h = area.h / (n > 2 ? 2.0f : 1.0f);
  return {area.x + (i % 2) * w, area.y + (i / 2) * h, w, h};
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
  const SDL_FRect area = gameArea(win, (float)top);
  auto show = [&](const SDL_FRect& r) {
    Video_drawGame(pixels, r.x, r.y, r.w, r.h, g_ui.shader, g_ui.bright);
  };
  if (g_ui.scale != 0) {   
    SDL_FRect d;   
    if (g_ui.scale == 2) {   
      d = area;  
    } else {   
      const float k = std::min(area.w / W, area.h / H);   
      d = {area.x + (area.w - W * k) / 2, area.y + (area.h - H * k) / 2, W * k, H * k};   
    }   
    show(d);   
    return;   
  }
  const int s = std::max(1, std::min((int)area.w / W, (int)area.h / H));   
  const SDL_FRect dst = {std::floor(area.x + (area.w - W * s) / 2), std::floor(area.y + (area.h - H * s) / 2),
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

#ifndef LEARNBOY_MOBILE
static void menuBar(SDL_Window* win, GameBoyColor& gb, int speedPercent, const GameUIScreens &screens,
                    GameUIResult& out) {
  Cartridge& cart = gb.cart;
  if (!ImGui::BeginMainMenuBar()) return;
  if (ImGui::BeginMenu("File")) {
    if (ImGui::MenuItem("Open ROM...")) Dialog_open(Pick::Rom, win, g_ui.rom_dir);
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
    if (ImGui::MenuItem("Return to library")) out.library = true;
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
      ImGui::Separator();
      if (ImGui::MenuItem("Close this game")) out.link_drop = true;
      if (ImGui::MenuItem("Close link")) out.link_close = true;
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
#else
static void phoneMenu(SDL_Window *win, GameBoyColor &gb, int speedPercent, const GameUIScreens &screens,
                      GameUIResult &out) {
  using mobile::Icon;
  Cartridge &cart = gb.cart;
  const Page shown = page;
  mobile::begin_sheet(win, page_opened);
  page_opened = false;

  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  const bool wide = ds.x > ds.y;
  const int columns = wide ? 5 : 3;
  const float gap = ImGui::GetStyle().ItemSpacing.x;
  const float width = ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ScrollbarSize;
  const float across = std::floor((width - (columns - 1) * gap) / columns);
  const float down = UI_px(wide ? 60 : 76);
  int count = 0;
  auto tile = [&](Icon icon, const char *label, bool active = false, bool enabled = true) {
    if (count++ % columns != 0)
      ImGui::SameLine();
    return mobile::tile(icon, label, across, down, active, enabled);
  };
  auto leave = [&] { showPage(Page::Closed); };

  if (shown == Page::Speed) {
    if (tile(Icon::Back, "Back"))
      showPage(Page::Main);
    for (const speed::Option &o : speed::kOptions)
      if (tile(Icon::Speed, o.label, speedPercent == o.percent)) {
        if (speedPercent != o.percent) {
          out.speed = o.percent;
          showToast(std::string("Emulation speed ") + o.badge);
        }
        leave();
      }
  } else if (shown == Page::Screen) {
    const char *const names[] = {"Sharp", "Fit", "Stretch"};
    if (tile(Icon::Back, "Back"))
      showPage(Page::Main);
    for (int i = 0; i < 3; i++)
      if (tile(Icon::Screen, names[i], g_ui.scale == i)) {
        g_ui.scale = i;
        Setting_save();
        leave();
      }
  } else if (shown == Page::Shaders) {
    if (tile(Icon::Back, "Back"))
      showPage(Page::Main);
    for (int i = 0; i < SHADER_COUNT; i++)
      if (tile(Icon::Sparkle, SHADER_NAMES[i], g_ui.shader == i)) {
        g_ui.shader = i;
        Setting_save();
        leave();
      }
  } else {
    if (tile(Icon::Play, "Resume"))
      leave();
    if (tile(Icon::Save, "Save state")) {
      StateMenu_open(StateMenuMode::Save);
      leave();
    }
    if (tile(Icon::Load, "Load state")) {
      StateMenu_open(StateMenuMode::Load);
      leave();
    }
    if (tile(Icon::Speed, "Speed", speedPercent != speed::kNormal))
      showPage(Page::Speed);
    if (tile(Icon::Screen, "Screen"))
      showPage(Page::Screen);
    if (tile(Icon::Sparkle, "Shaders"))
      showPage(Page::Shaders);
    if (tile(Icon::Cheat, "Cheats")) {
      if (!cheats_window.isOpen())
        cheats_window.toggle();
      leave();
    }
    if (screens.list.empty()) {
      if (tile(Icon::Link, "Linked state")) {
        out.link_add = true;
        leave();
      }
      if (screens.net && tile(Icon::Wifi, "Link a friend")) {
        LinkWindow_open();
        leave();
      }
    } else {
      if (tile(Icon::Link, "Add player", false, (int)screens.list.size() < screens.max)) {
        out.link_add = true;
        leave();
      }
      if (tile(Icon::Next, oneAtATime() ? "Swap game" : "Next player")) {
        if (oneAtATime())
          swapGame(screens, out);
        else
          out.link_next = true;
        leave();
      }
      if (tile(Icon::CloseGame, "Close this game")) {
        out.link_drop = true;
        leave();
      }
      if (tile(Icon::Unlink, "Close link")) {
        out.link_close = true;
        leave();
      }
    }
    const fs::path beside = fs::path(gb.rom_path()).parent_path() / fs::path(cart.SavePath()).filename();
    if (tile(Icon::Import, "Import save", false, cart.has_battery())) {
      dialog_save = cart.SavePath();
      Dialog_open(Pick::ImportSave, win, beside.string());
      leave();
    }
    if (tile(Icon::Export, "Export save", false, cart.has_battery())) {
      dialog_save = cart.SavePath();
      Dialog_open(Pick::ExportSave, win, beside.string());
      leave();
    }
    if (tile(Icon::File, "Open file")) {
      Dialog_open(Pick::Rom, win, g_ui.rom_dir);
      leave();
    }
    if (tile(Icon::Gear, "Settings")) {
      out.settings = true;
      leave();
    }
    if (tile(Icon::Library, "Return to library")) {
      out.library = true;
      leave();
    }
    if (tile(Icon::Quit, "Quit")) {
      out.quit = true;
      leave();
    }

    ImGui::Dummy(ImVec2(0, UI_px(6)));
    const float bar = wide ? std::floor((width - gap) / 2) : width;
    const float row = ImGui::GetCursorPosY();
    ImGui::BeginGroup();
    int bright = (int)std::lround(g_ui.bright * 100.0f);
    UI_SliderResult slid = UI_slider("Brightness", &bright, 50, 150, "%", bar);
    if (slid.changed)
      g_ui.bright = bright / 100.0f;
    if (slid.released)
      Setting_save();
    ImGui::EndGroup();
    if (wide) {
      ImGui::SameLine();
      ImGui::SetCursorPosY(row);
    }
    ImGui::BeginGroup();
    slid = UI_slider("Volume", &g_ui.volume, 0, 100, "%", bar);
    if (slid.changed)
      gb.apu.set_volume(g_ui.volume / 100.0f);
    if (slid.released)
      Setting_save();
    ImGui::EndGroup();
  }
  mobile::end_sheet();
}

static void chooserBar(SDL_Window *win) {
  const SDL_FRect safe = mobile::safe_area(win);
  ImGui::SetNextWindowPos(ImVec2(safe.x + safe.w * 0.5f, safe.y + UI_px(4)), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
  ImGui::Begin("##chooser", nullptr,
               ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                   ImGuiWindowFlags_NoSavedSettings);
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted("Tap the game you want");
  ImGui::SameLine();
  if (ImGui::Button("Cancel"))
    choosing = false;
  ImGui::End();
}
#endif

GameUIResult GameUI_frame(SDL_Window *win, const uint32_t *pixels, GameBoyColor &gb,
                          const std::string &rom, int speedPercent, const GameUIScreens &screens) {
  CheatManager &cheats = gb.cheats;
  GameUIResult out;
#ifdef LEARNBOY_MOBILE
  if (screens.list.size() < 3 || !oneAtATime())
    choosing = false;
  mobile::set_swap(!screens.list.empty() && oneAtATime() ? screens.active + 1 : 0);
#endif
  SDL_Event e;
  while (SDL_PollEvent(&e)) {
    ImGui_ImplSDL3_ProcessEvent(&e);
    UI_HandleHotkeys(e, win);
    if (!screens.list.empty() && e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_TAB &&
        !(e.key.mod & SDL_KMOD_ALT) && !ImGui::GetIO().WantTextInput && !StateMenu_isOpen())
      out.link_next = true;
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) out.quit = true;
#ifdef LEARNBOY_MOBILE
    if (buttons_shown) mobile::finger_event(win, e);
    if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat && e.key.key == SDLK_AC_BACK) {
      if (choosing) choosing = false;
      else if (page != Page::Closed) showPage(page == Page::Main ? Page::Closed : Page::Main);
      else if (StateMenu_isOpen()) StateMenu_close();
      else if (cheats_window.isOpen()) cheats_window.toggle();
      else showPage(Page::Main);
    }
#endif
  }
#ifdef LEARNBOY_MOBILE
  if (buttons_shown) out.touch = mobile::buttons_down(win);
#endif
  std::string path;
  switch (Dialog_poll(path)) {
  case Pick::Rom: out.load = path; break;
  case Pick::ImportSave: if (importSave(gb, path)) out.load = rom; break;
  case Pick::ExportSave: exportSave(gb, path); break;
  default: break;
  }

  if (speedPercent > speed::kNormal && !GameUI_paused() && out.load.empty()) {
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
#ifdef LEARNBOY_MOBILE
  (void)mouse_y;
  const bool showMenu = true;
#else
  const bool showMenu =
      !fs || (mouse_y >= 0 && mouse_y < 40) ||
      ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId |
                                      ImGuiPopupFlags_AnyPopupLevel);
#endif
#ifdef LEARNBOY_MOBILE
  switch (mobile::take_action(win)) {
  case mobile::Action::Menu: showPage(Page::Main); break;
  case mobile::Action::Save: StateMenu_open(StateMenuMode::Save); break;
  case mobile::Action::Load: StateMenu_open(StateMenuMode::Load); break;
  case mobile::Action::Fast:
    out.speed = speedPercent > speed::kNormal ? speed::kNormal : kFastForward;
    showToast(std::string("Emulation speed ") + speed::badge(out.speed));
    break;
  case mobile::Action::Swap: swapGame(screens, out); break;
  case mobile::Action::None: break;
  }
#endif
#ifdef LEARNBOY_MOBILE
  page_pauses = !screens.net || screens.net->state() == NetLink::State::Off;
  if (page != Page::Closed) phoneMenu(win, gb, speedPercent, screens, out);
#else
  if (showMenu) menuBar(win, gb, speedPercent, screens, out);
#endif
#ifdef LEARNBOY_MOBILE
  const bool split = !screens.list.empty() && (!oneAtATime() || choosing);
  if (split) linkedOverlay(win, (float)top, screens, out);
  if (choosing) {
    chooserBar(win);
    if (out.link_select >= 0) choosing = false;
  }
  if (oneAtATime() && out.link_select >= 0 && out.link_select < (int)screens.list.size() &&
      out.link_select != screens.active) {
    const std::string &label = screens.list[(size_t)out.link_select].label;
    showToast(label.substr(0, label.find("  [")));
  }
#else
  const bool split = !screens.list.empty();
  if (split) linkedOverlay(win, (float)top, screens, out);
#endif
  out.state = StateMenu_draw(gb, gb.state_path());
  drawOverlays(speedPercent, showMenu);
  cheats_window.draw(cheats, std::filesystem::path(rom).stem().string()); 
  if (screens.net) LinkWindow_draw(*screens.net);
  out.typing = ImGui::GetIO().WantTextInput || cheats_window.HasFocus();
#ifdef LEARNBOY_MOBILE
  buttons_shown = page == Page::Closed && !choosing && !StateMenu_isOpen() && !cheats_window.isOpen() &&
                  !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
  if (buttons_shown) {
    mobile::draw_buttons(win, out.touch, speedPercent > speed::kNormal);
  } else {
    mobile::release_all();
    out.touch = 0;
  }
#endif
  ImGui::Render();

  Video_clear(0.0f, 0.0f, 0.0f);
  if (split) drawLinked(win, (float)top, screens);
  else drawGame(win, screens.list.empty() ? pixels : screens.list[(size_t)screens.active].pixels, top);
  ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
  SDL_GL_SwapWindow(win);
  return out;
}

bool GameUI_paused() {
#ifdef LEARNBOY_MOBILE
  if ((page != Page::Closed && page_pauses) || choosing)
    return true;
#endif
  return StateMenu_isOpen();
}

void GameUI_message(const std::string &text, bool error) { showToast(text, error); }

void GameUI_stateResult(const StateRequest &request, bool ok, const std::string &message) {
  showToast(message, !ok);
  if (!ok || request.kind == StateRequest::Erase)
    StateMenu_refresh(); 
  else
    StateMenu_close(); 
}

void GameUI_reset() {
#ifdef LEARNBOY_MOBILE
  showPage(Page::Closed);
  choosing = false;
#endif
  StateMenu_close();
  toast_until = 0;
}

void GameUI_shutdown() {
  StateMenu_shutdown();
#ifdef LEARNBOY_MOBILE
  mobile::free_art();
#endif
}
