#include "SettingsTab.h"
#include "AppState.h"
#include "Fonts.h"
#include "UI.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>

namespace {
int capture_button = -1;
int capture_slot = 0;
int dragged_size = 0;
std::string message;
std::vector<FontEntry> fonts;

std::string keyName(int scancode) {
  if (!scancode)
    return "-";
  const SDL_Scancode code = (SDL_Scancode)scancode;
  const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false));
  if (!name || !*name)
    name = SDL_GetScancodeName(code);
  return name && *name ? std::string(name) : "Key " + std::to_string(scancode);
}

void readableText() {
  float &r = g_ui.text[0], &g = g_ui.text[1], &b = g_ui.text[2];
  const float brightest = std::max({r, g, b});
  if (brightest < 0.55f) {
    const float add = 0.55f - brightest;
    r += add;
    g += add;
    b += add;
  }
}

void drawLook(SDL_Window *win, float width) {
  if (!ImGui::CollapsingHeader("Look", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  if (fonts.empty())
    fonts = Fonts_list();

  std::string current = g_ui.font.empty() ? "Pixel (classic)" : g_ui.font + " (missing)";
  for (const FontEntry &f : fonts)
    if (f.id == g_ui.font)
      current = f.name;
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo("Font", current.c_str())) {
    for (const FontEntry &f : fonts)
      if (ImGui::Selectable(f.name.c_str(), f.id == g_ui.font)) {
        g_ui.font = f.id;
        message.clear();
        Setting_save();
      }
    ImGui::EndCombo();
  }
  if (ImGui::Button("Add a font..."))
    Dialog_open(Pick::Font, win);
  if (!message.empty()) {
    ImGui::SameLine();
    ImGui::TextUnformatted(message.c_str());
  }

  int size = dragged_size ? dragged_size : g_ui.font_size;
  const UI_SliderResult slid = UI_slider("Text size", &size, UI_FONT_MIN, UI_FONT_MAX, "", width);
  if (slid.changed)
    dragged_size = size;
  if (slid.released) {
    g_ui.font_size = size;
    dragged_size = 0;
    Setting_save();
  }

  ImGui::ColorEdit3("Text colour", g_ui.text, ImGuiColorEditFlags_NoInputs);
  if (ImGui::IsItemDeactivatedAfterEdit()) {
    readableText();
    Setting_save();
  }
  ImGui::ColorEdit3("Glow colour", g_ui.accent, ImGuiColorEditFlags_NoInputs);
  if (ImGui::IsItemDeactivatedAfterEdit())
    Setting_save();

  if (ImGui::Button("Reset look")) {
    const UISetting def;
    g_ui.font = def.font;
    g_ui.font_size = def.font_size;
    std::copy(def.text, def.text + 3, g_ui.text);
    std::copy(def.accent, def.accent + 3, g_ui.accent);
    message.clear();
    Setting_save();
  }
  ImGui::Dummy(ImVec2(0, UI_px(8)));
}

void drawScreenAndSound(float width) {
  if (!ImGui::CollapsingHeader("Screen and sound", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  int bright = (int)(g_ui.bright * 100.0f + 0.5f);
  UI_SliderResult slid = UI_slider("Brightness", &bright, 50, 150, "%", width);
  if (slid.changed)
    g_ui.bright = bright / 100.0f;
  if (slid.released)
    Setting_save();
  slid = UI_slider("Volume", &g_ui.volume, 0, 100, "%", width);
  if (slid.released)
    Setting_save();
  ImGui::Dummy(ImVec2(0, UI_px(8)));
}

void drawControls(float width) {
  if (!ImGui::CollapsingHeader("Controls", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
  ImGui::TextDisabled("Click a box, then press a key. Esc cancels, Delete clears. Tab and F11 are taken.");
  ImGui::PopTextWrapPos();

  if (ImGui::BeginTable("keys", 3, ImGuiTableFlags_BordersInnerH, ImVec2(width, 0))) {
    ImGui::TableSetupColumn("Button", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Key", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableSetupColumn("Second key", ImGuiTableColumnFlags_WidthStretch);
    ImGui::TableHeadersRow();
    for (int i = 0; i < KeyMap::kButtons; i++) {
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextUnformatted(kButtonNames[i]);
      for (int slot = 0; slot < KeyMap::kSlots; slot++) {
        ImGui::TableNextColumn();
        ImGui::PushID(i * KeyMap::kSlots + slot);
        const bool waiting = capture_button == i && capture_slot == slot;
        const std::string label = waiting ? "Press a key..." : keyName(g_ui.keys.key[i][slot]);
        if (ImGui::Button(label.c_str(), ImVec2(-1, 0))) {
          capture_button = i;
          capture_slot = slot;
        }
        ImGui::PopID();
      }
    }
    ImGui::EndTable();
  }
  if (ImGui::Button("Reset keys")) {
    g_ui.keys = Keys_default();
    SettingsTab_cancel();
    Setting_save();
  }
}
}

bool SettingsTab_event(const SDL_Event &e) {
  if (capture_button < 0 || e.type != SDL_EVENT_KEY_DOWN)
    return false;
  if (e.key.repeat)
    return true;
  const int code = e.key.scancode;
  if (code == SDL_SCANCODE_ESCAPE) {
    SettingsTab_cancel();
  } else if (code == SDL_SCANCODE_DELETE) {
    g_ui.keys.key[capture_button][capture_slot] = 0;
    SettingsTab_cancel();
    Setting_save();
  } else if (Keys_allowed(code)) {
    Keys_bind(g_ui.keys, capture_button, capture_slot, code);
    SettingsTab_cancel();
    Setting_save();
  }
  return true;
}

void SettingsTab_cancel() { capture_button = -1; }

void SettingsTab_draw(SDL_Window *win, float width) {
  const float narrow = std::min(width, UI_px(560));
  ImGui::BeginChild("settings", ImVec2(narrow + ImGui::GetStyle().ScrollbarSize + 4, 0));
  drawLook(win, std::min(narrow, UI_px(280)));
  drawScreenAndSound(std::min(narrow, UI_px(280)));
  drawControls(narrow);
  ImGui::EndChild();
}

void SettingsTab_fontPicked(const std::string &path) {
  std::string id;
  if (Fonts_add(path, id, message)) {
    g_ui.font = id;
    Setting_save();
  }
  fonts = Fonts_list();
}
