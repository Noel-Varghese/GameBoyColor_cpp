#include "SavesTab.h"
#include "UI.h"
#include "../SAVES/SaveStore.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <cstdio>
#include <filesystem>

namespace fs = std::filesystem;

namespace {
SaveStore *store = nullptr;
std::vector<std::string> running;
std::vector<SaveStore::File> saves, backups;
std::string message;
fs::path chosen;
char new_name[128] = "";
uint64_t listed_at = 0;
bool stale = true;

bool in_use(const fs::path &sav) {
  std::error_code ec;
  for (const std::string &used : running)
    if (fs::equivalent(sav, used, ec) || sav.string() == used)
      return true;
  return false;
}

void refresh() {
  if (!stale && SDL_GetTicks() - listed_at < 1000)
    return;
  saves = store->saves();
  backups = store->backups();
  listed_at = SDL_GetTicks();
  stale = false;
}

bool button(const char *label, bool enabled) {
  ImGui::BeginDisabled(!enabled);
  const bool clicked = ImGui::Button(label);
  ImGui::EndDisabled();
  return clicked;
}

void text_cell(const std::string &text) {
  ImGui::TableNextColumn();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(text.c_str());
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("%s", text.c_str());
}

std::string kilobytes(uintmax_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.0f KB", (double)bytes / 1024.0);
  return text;
}

float buttons_width(std::initializer_list<const char *> labels) {
  const ImGuiStyle &style = ImGui::GetStyle();
  float width = 0;
  for (const char *label : labels)
    width += ImGui::CalcTextSize(label).x + 2 * style.FramePadding.x + style.ItemSpacing.x;
  return width;
}

bool begin_list(const char *id, float width, float actions) {
  if (!ImGui::BeginTable(id, 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH, ImVec2(width, 0)))
    return false;
  ImGui::TableSetupColumn("File", ImGuiTableColumnFlags_WidthStretch, 1.3f);
  ImGui::TableSetupColumn("Game", ImGuiTableColumnFlags_WidthStretch, 1.0f);
  ImGui::TableSetupColumn("Size", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("9999 KB").x);
  ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, actions);
  ImGui::TableHeadersRow();
  return true;
}

void draw_saves(SDL_Window *win, float width) {
  if (saves.empty()) {
    ImGui::TextDisabled("No saves yet. Play a game that saves and it will show up here.");
    return;
  }
  bool ask_rename = false, ask_delete = false;
  if (begin_list("saves", width, buttons_width({"Export", "Rename", "Replace", "Delete"}))) {
    for (const SaveStore::File &f : saves) {
      const bool used = in_use(f.path), linked = !f.game.empty();
      ImGui::PushID(f.name.c_str());
      ImGui::TableNextRow();
      text_cell(f.name);
      text_cell(used ? f.game + " (running)" : linked ? f.game : "not linked yet");
      text_cell(kilobytes(f.size));
      ImGui::TableNextColumn();
      if (button("Export", true)) {
        chosen = f.path;
        Dialog_open(Pick::ListExport, win, (fs::path(g_ui.rom_dir) / f.name).string());
      }
      ImGui::SameLine();
      if (button("Rename", !used)) {
        chosen = f.path;
        std::snprintf(new_name, sizeof(new_name), "%s", f.path.stem().string().c_str());
        ask_rename = true;
      }
      ImGui::SameLine();
      if (button("Replace", !used && linked)) {
        chosen = f.path;
        Dialog_open(Pick::ListImport, win);
      }
      ImGui::SameLine();
      if (button("Delete", !used)) {
        chosen = f.path;
        ask_delete = true;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (ask_rename)
    ImGui::OpenPopup("Rename save");
  if (ask_delete)
    ImGui::OpenPopup("Delete save");

  if (ImGui::BeginPopupModal("Rename save", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::SetNextItemWidth(UI_px(320));
    const bool enter = ImGui::InputText("##name", new_name, sizeof(new_name), ImGuiInputTextFlags_EnterReturnsTrue);
    if (ImGui::Button("Rename") || enter) {
      store->rename(chosen, new_name, message);
      stale = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
      ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }

  if (ImGui::BeginPopupModal("Delete save", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Delete %s?", chosen.filename().string().c_str());
    ImGui::TextDisabled("A copy stays in SAV/BCK.");
    if (ImGui::Button("Delete")) {
      store->remove(chosen, message);
      stale = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
      ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}

void draw_backups(float width) {
  if (!ImGui::CollapsingHeader("Backups (SAV/BCK)"))
    return;
  if (backups.empty()) {
    ImGui::TextDisabled("No backups yet.");
    return;
  }
  bool ask_delete = false;
  if (begin_list("backups", width, buttons_width({"Restore", "Delete"}))) {
    for (const SaveStore::File &f : backups) {
      ImGui::PushID(f.path.string().c_str());
      ImGui::TableNextRow();
      text_cell(f.name);
      text_cell(f.game);
      text_cell(kilobytes(f.size));
      ImGui::TableNextColumn();
      if (button("Restore", !in_use(store->restore_target(f.path)))) {
        store->restore(f.path, message);
        stale = true;
      }
      ImGui::SameLine();
      if (button("Delete", true)) {
        chosen = f.path;
        ask_delete = true;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (ask_delete)
    ImGui::OpenPopup("Delete backup");
  if (ImGui::BeginPopupModal("Delete backup", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
    ImGui::Text("Delete %s for good?", chosen.filename().string().c_str());
    if (ImGui::Button("Delete")) {
      store->erase_backup(chosen, message);
      stale = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Cancel"))
      ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
}
} // namespace

void SavesTab_set(SaveStore *s, const std::vector<std::string> &used) {
  store = s;
  running = used;
  message.clear();
  stale = true;
}

void SavesTab_draw(SDL_Window *win, float width) {
  if (!store) {
    ImGui::TextDisabled("Saves are not available.");
    return;
  }
  refresh();
  ImGui::Text("Your saves");
  ImGui::SameLine();
  if (ImGui::Button("Open folder"))
    SDL_OpenURL(store->sav_dir().string().c_str());
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
  ImGui::TextDisabled("%s", store->sav_dir().string().c_str());
  if (!message.empty())
    ImGui::TextUnformatted(message.c_str());
  ImGui::PopTextWrapPos();
  ImGui::Dummy(ImVec2(0, 6));
  draw_saves(win, width);
  ImGui::Dummy(ImVec2(0, 10));
  draw_backups(width);
}

void SavesTab_picked(Pick what, const std::string &path) {
  if (!store || chosen.empty() || (in_use(chosen) && what == Pick::ListImport))
    return;
  if (what == Pick::ListExport)
    store->export_to(chosen, path, message);
  else if (what == Pick::ListImport)
    store->import(chosen, path, message);
  stale = true;
}
