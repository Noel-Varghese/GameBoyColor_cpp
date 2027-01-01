#include "SettingsTab.h"
#include "AppState.h"
#include "Fonts.h"
#include "UI.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>

#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif
namespace {
int capture_button = -1;
int capture_slot = 0;
#ifndef LEARNBOY_MOBILE
int dragged_size = 0;
#endif
std::string message;
std::vector<FontEntry> fonts;

#ifndef LEARNBOY_MOBILE
std::string keyName(int scancode) {
  if (!scancode)
    return "-";
  const SDL_Scancode code = (SDL_Scancode)scancode;
  const char *name = SDL_GetKeyName(SDL_GetKeyFromScancode(code, SDL_KMOD_NONE, false));
  if (!name || !*name)
    name = SDL_GetScancodeName(code);
  return name && *name ? std::string(name) : "Key " + std::to_string(scancode);
}
#endif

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

#ifdef LEARNBOY_MOBILE
ImU32 solid(float r, float g, float b) { return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, 1.0f)); }

template <class Paint> bool colourBar(const char *name, float &value, float width, Paint paint) {
  ImGui::TextUnformatted(name);
  const float height = UI_px(30), knob = UI_px(6);
  const ImVec2 a = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(name, ImVec2(width, height));
  bool changed = false;
  if (ImGui::IsItemActive()) {
    const float now = std::clamp((ImGui::GetIO().MousePos.x - a.x) / width, 0.0f, 1.0f);
    changed = now != value;
    value = now;
  }
  ImDrawList *dl = ImGui::GetWindowDrawList();
  constexpr int steps = 12;
  for (int i = 0; i < steps; i++) {
    const ImU32 left = paint((float)i / steps), right = paint((float)(i + 1) / steps);
    dl->AddRectFilledMultiColor(ImVec2(a.x + width * i / steps, a.y),
                                ImVec2(a.x + width * (i + 1) / steps, a.y + height), left, right, right, left);
  }
  const float x = std::clamp(a.x + value * width, a.x + knob, a.x + width - knob);
  const ImVec2 from(x - knob, a.y - UI_px(2)), to(x + knob, a.y + height + UI_px(2));
  dl->AddRect(from, to, IM_COL32(0, 0, 0, 255), UI_px(4), 0, UI_px(4));
  dl->AddRect(from, to, IM_COL32(255, 255, 255, 255), UI_px(4), 0, UI_px(2));
  return changed;
}

void colourSheet(SDL_Window *win, const char *label, float *rgb, bool text, float *hsv) {
  static const float presets[][3] = {
      {0.95f, 0.95f, 0.95f}, {1.0f, 0.95f, 0.80f}, {1.0f, 0.82f, 0.15f}, {1.0f, 0.55f, 0.20f},
      {1.0f, 0.35f, 0.35f}, {1.0f, 0.45f, 0.75f}, {0.72f, 0.52f, 1.0f}, {0.38f, 0.62f, 1.0f},
      {0.30f, 0.85f, 0.95f}, {0.40f, 0.95f, 0.70f}, {0.55f, 0.90f, 0.30f}, {0.72f, 0.72f, 0.76f}};
  const SDL_FRect s = mobile::safe_area(win);
  ImGui::SetNextWindowPos(ImVec2(s.x + s.w * 0.5f, s.y + s.h * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(s.w * 0.92f, UI_px(380)), 0));
  if (!ImGui::BeginPopupModal("colour", nullptr,
                              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize))
    return;
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(UI_Accent(1.0f)), "%s", label);
  const float inner = ImGui::GetContentRegionAvail().x, gap = ImGui::GetStyle().ItemSpacing.x;
  const int columns = s.w > s.h ? 6 : 4;
  const float side = std::floor((inner - (columns - 1) * gap) / columns);
  const float tall = std::min(side, UI_px(46));
  bool picked = false, done = false;
  for (int i = 0; i < IM_ARRAYSIZE(presets); i++) {
    const float *c = presets[i];
    if (i % columns)
      ImGui::SameLine();
    ImGui::PushID(i);
    const ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + side, a.y + tall);
    if (ImGui::InvisibleButton("swatch", ImVec2(side, tall))) {
      std::copy(c, c + 3, rgb);
      ImGui::ColorConvertRGBtoHSV(c[0], c[1], c[2], hsv[0], hsv[1], hsv[2]);
      picked = true;
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(a, b, solid(c[0], c[1], c[2]), UI_px(8));
    if (std::fabs(rgb[0] - c[0]) + std::fabs(rgb[1] - c[1]) + std::fabs(rgb[2] - c[2]) < 0.02f) {
      dl->AddRect(a, b, IM_COL32(0, 0, 0, 255), UI_px(8), 0, UI_px(5));
      dl->AddRect(a, b, IM_COL32(255, 255, 255, 255), UI_px(8), 0, UI_px(2));
    }
    ImGui::PopID();
  }

  bool moved = colourBar("Colour", hsv[0], inner, [](float t) {
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(t * 0.999f, 0.85f, 1.0f, r, g, b);
    return solid(r, g, b);
  });
  bool let_go = ImGui::IsItemDeactivated();
  moved |= colourBar("Strength", hsv[1], inner, [hsv](float t) {
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(hsv[0] * 0.999f, t, 1.0f, r, g, b);
    return solid(r, g, b);
  });
  let_go |= ImGui::IsItemDeactivated();
  moved |= colourBar("Brightness", hsv[2], inner, [hsv](float t) {
    float r, g, b;
    ImGui::ColorConvertHSVtoRGB(hsv[0] * 0.999f, hsv[1], t, r, g, b);
    return solid(r, g, b);
  });
  let_go |= ImGui::IsItemDeactivated();
  if (moved)
    ImGui::ColorConvertHSVtoRGB(hsv[0] * 0.999f, hsv[1], hsv[2], rgb[0], rgb[1], rgb[2]);
  if (text && (moved || picked))
    readableText();
  if (text && let_go)
    hsv[2] = std::max({rgb[0], rgb[1], rgb[2]});

  ImGui::Dummy(ImVec2(0, UI_px(4)));
  done = ImGui::Button("Done", ImVec2(inner, UI_px(40)));
  if (picked || let_go || done)
    Setting_save();
  if (done)
    ImGui::CloseCurrentPopup();
  mobile::drag_scroll();
  ImGui::EndPopup();
}

void colourRow(SDL_Window *win, const char *label, float *rgb, bool text, float width) {
  static float hsv[3];
  ImGui::PushID(label);
  const float height = UI_px(40), pad = UI_px(7);
  const ImVec2 a = ImGui::GetCursorScreenPos();
  if (ImGui::Button("##open", ImVec2(width, height))) {
    ImGui::ColorConvertRGBtoHSV(rgb[0], rgb[1], rgb[2], hsv[0], hsv[1], hsv[2]);
    ImGui::OpenPopup("colour");
  }
  ImDrawList *dl = ImGui::GetWindowDrawList();
  const ImVec2 from(a.x + pad, a.y + pad), to(a.x + pad + UI_px(48), a.y + height - pad);
  dl->AddRectFilled(from, to, solid(rgb[0], rgb[1], rgb[2]), UI_px(6));
  dl->AddRect(from, to, IM_COL32(255, 255, 255, 90), UI_px(6));
  dl->AddText(ImVec2(to.x + pad * 2, a.y + (height - ImGui::GetTextLineHeight()) * 0.5f),
              ImGui::GetColorU32(ImGuiCol_Text), label);
  colourSheet(win, label, rgb, text, hsv);
  ImGui::PopID();
}
#endif

void drawLook(SDL_Window *win, float width) {
  if (!ImGui::CollapsingHeader("Look", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  if (fonts.empty())
    fonts = Fonts_list();

  std::string current = g_ui.font.empty() ? "Pixel (classic)" : g_ui.font + " (missing)";
  for (const FontEntry &f : fonts)
    if (f.id == g_ui.font)
      current = f.name;
#ifdef LEARNBOY_MOBILE
  ImGui::TextUnformatted("Font");
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo("##font", current.c_str())) {
#else
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo("Font", current.c_str())) {
#endif
    for (const FontEntry &f : fonts)
      if (ImGui::Selectable(f.name.c_str(), f.id == g_ui.font)) {
        g_ui.font = f.id;
        message.clear();
        Setting_save();
      }
#ifdef LEARNBOY_MOBILE
    mobile::drag_scroll();
#endif
    ImGui::EndCombo();
  }
#ifdef LEARNBOY_MOBILE
  if (ImGui::Button("Add a font...", ImVec2(width, 0)))
#else
  if (ImGui::Button("Add a font..."))
#endif
    Dialog_open(Pick::Font, win);
  if (!message.empty()) {
    ImGui::SameLine();
    ImGui::TextUnformatted(message.c_str());
  }

#ifndef LEARNBOY_MOBILE
  int size = dragged_size ? dragged_size : g_ui.font_size;
  const UI_SliderResult slid = UI_slider("Text size", &size, UI_FONT_MIN, UI_FONT_MAX, "", width);
  if (slid.changed)
    dragged_size = size;
  if (slid.released) {
    g_ui.font_size = size;
    dragged_size = 0;
    Setting_save();
  }
#endif

#ifdef LEARNBOY_MOBILE
  colourRow(win, "Text colour", g_ui.text, true, width);
  colourRow(win, "Glow colour", g_ui.accent, false, width);

  if (ImGui::Button("Reset look", ImVec2(width, 0))) {
#else
  ImGui::ColorEdit3("Text colour", g_ui.text, ImGuiColorEditFlags_NoInputs);
  if (ImGui::IsItemDeactivatedAfterEdit()) {
    readableText();
    Setting_save();
  }
  ImGui::ColorEdit3("Glow colour", g_ui.accent, ImGuiColorEditFlags_NoInputs);
  if (ImGui::IsItemDeactivatedAfterEdit())
    Setting_save();

  if (ImGui::Button("Reset look")) {
#endif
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

#ifdef LEARNBOY_MOBILE
void drawTouch(float width) {
  if (!ImGui::CollapsingHeader("Touch buttons", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  const char *const themes[UI_THEMES] = {"Classic (grey)", "Outline (blue)"};
  ImGui::TextUnformatted("Theme");
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo("##theme", themes[g_ui.theme])) {
    for (int i = 0; i < UI_THEMES; i++)
      if (ImGui::Selectable(themes[i], i == g_ui.theme)) {
        g_ui.theme = i;
        Setting_save();
      }
    mobile::drag_scroll();
    ImGui::EndCombo();
  }
  const UI_SliderResult slid = UI_slider("Button opacity", &g_ui.opacity, 15, 100, "%", width);
  if (slid.released)
    Setting_save();
  mobile::preview(width);
  if (ImGui::Button("Move buttons", ImVec2(width, 0)))
    mobile::open_editor();
  if (ImGui::Button("Reset positions", ImVec2(width, 0)))
    mobile::reset_layout();
  ImGui::Dummy(ImVec2(0, UI_px(8)));
}
#endif

#ifdef LEARNBOY_MOBILE
void drawLinkedGames(float width) {
  if (!ImGui::CollapsingHeader("Linked games", ImGuiTreeNodeFlags_DefaultOpen))
    return;
  const float half = std::floor((width - ImGui::GetStyle().ItemSpacing.x) * 0.5f);
  if (mobile::link_card(false, "One at a time", half, g_ui.link_view == 0)) {
    g_ui.link_view = 0;
    Setting_save();
  }
  ImGui::SameLine();
  if (mobile::link_card(true, "Split screen", half, g_ui.link_view == 1)) {
    g_ui.link_view = 1;
    Setting_save();
  }
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
  ImGui::TextDisabled("%s", g_ui.link_view == 0
                                ? "One game fills the screen. Tap the swap button to change. With 3 or 4 games it "
                                  "asks which one. Drag the button to move it."
                                : "Every game is on screen. Tap one to play it.");
  ImGui::PopTextWrapPos();
  ImGui::Dummy(ImVec2(0, UI_px(8)));
}
#endif

#ifndef LEARNBOY_MOBILE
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
#endif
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
#ifdef LEARNBOY_MOBILE
  const float narrow = std::min(width, UI_px(420));
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::floor((width - narrow) * 0.5f));
  ImGui::BeginChild("settings", ImVec2(narrow + ImGui::GetStyle().ScrollbarSize, 0));
  drawTouch(narrow);
  drawLinkedGames(narrow);
  drawLook(win, narrow);
  drawScreenAndSound(narrow);
  mobile::drag_scroll();
#else
  const float narrow = std::min(width, UI_px(560));
  ImGui::BeginChild("settings", ImVec2(narrow + ImGui::GetStyle().ScrollbarSize + 4, 0));
  drawLook(win, std::min(narrow, UI_px(280)));
  drawScreenAndSound(std::min(narrow, UI_px(280)));
  drawControls(narrow);
#endif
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
