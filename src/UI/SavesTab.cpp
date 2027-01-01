#include "SavesTab.h"
#include "UI.h"
#include "../SAVES/SaveStore.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif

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

std::string kilobytes(uintmax_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.0f KB", (double)bytes / 1024.0);
  return text;
}

#ifdef LEARNBOY_MOBILE
fs::path noted, opened;
std::string asked;

std::string pretty(std::string name) {
  for (const char *end : {".gbc", ".GBC", ".gb", ".GB", ".sav", ".SAV", ".zip", ".ZIP", ".7z", ".7Z"}) {
    const size_t at = name.rfind(end), length = std::strlen(end);
    if (at != std::string::npos && (at + length == name.size() || name[at + length] == ' ')) {
      name.erase(at, length);
      break;
    }
  }
  return name;
}

std::string when(int year, int month, int day, int hour, int minute) {
  static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                       "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  if (month < 1 || month > 12)
    return "";
  char text[48];
  std::snprintf(text, sizeof(text), "%d %s %d, %02d:%02d", day, months[month - 1], year, hour, minute);
  return text;
}

std::string saved_at(const fs::path &file) {
  SDL_PathInfo info;
  SDL_DateTime date;
  if (!SDL_GetPathInfo(file.string().c_str(), &info) || !SDL_TimeToDateTime(info.modify_time, &date, true))
    return "";
  return when(date.year, date.month, date.day, date.hour, date.minute);
}

std::string copy_label(const fs::path &copy) {
  const std::string stem = copy.stem().string();
  const size_t at = stem.rfind(" (backup ");
  if (at == std::string::npos)
    return stem;
  const std::string rest = stem.substr(at + 9);
  if (rest.rfind("before load", 0) == 0)
    return "From before your last state load";
  int year = 0, month = 0, day = 0, hour = 0, minute = 0;
  if (std::sscanf(rest.c_str(), "%d-%d-%d %d-%d", &year, &month, &day, &hour, &minute) == 5)
    return when(year, month, day, hour, minute);
  return stem;
}

float half_of(float width) { return std::floor((width - ImGui::GetStyle().ItemSpacing.x) * 0.5f); }

bool tap(const char *label, float width, bool enabled = true) {
  ImGui::BeginDisabled(!enabled);
  const bool clicked = ImGui::Button(label, ImVec2(width, UI_px(40)));
  ImGui::EndDisabled();
  return clicked;
}

void faded(const std::string &text) {
  ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
  ImGui::TextWrapped("%s", text.c_str());
  ImGui::PopStyleColor();
}

ImVec2 card_from;
float card_pad = 0;

float begin_card(float width) {
  card_from = ImGui::GetCursorScreenPos();
  card_pad = UI_px(10);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->ChannelsSplit(2);
  dl->ChannelsSetCurrent(1);
  ImGui::SetCursorScreenPos(ImVec2(card_from.x + card_pad, card_from.y + card_pad));
  ImGui::BeginGroup();
  const float inner = width - 2 * card_pad;
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + inner);
  return inner;
}

void end_card(float width) {
  ImGui::PopTextWrapPos();
  ImGui::EndGroup();
  const ImVec2 to(card_from.x + width, ImGui::GetItemRectMax().y + card_pad);
  ImDrawList *dl = ImGui::GetWindowDrawList();
  dl->ChannelsSetCurrent(0);
  dl->AddRectFilled(card_from, to, IM_COL32(30, 30, 34, 255), UI_px(10));
  dl->AddRect(card_from, to, IM_COL32(66, 66, 72, 255), UI_px(10));
  dl->ChannelsMerge();
  ImGui::SetCursorScreenPos(ImVec2(card_from.x, to.y));
  ImGui::Dummy(ImVec2(width, UI_px(4)));
}

std::vector<SaveStore::File> copies_of(const fs::path &sav) {
  std::vector<SaveStore::File> ones;
  for (auto it = backups.rbegin(); it != backups.rend(); ++it)
    if (store->restore_target(it->path) == sav)
      ones.push_back(*it);
  return ones;
}

void note(const fs::path &sav) {
  if (!message.empty() && noted == sav) {
    ImGui::PushStyleColor(ImGuiCol_Text, UI_Accent(1.0f));
    ImGui::TextWrapped("%s", message.c_str());
    ImGui::PopStyleColor();
  }
}

void draw_copies(const fs::path &sav, const std::string &title, float inner, const char *&popup) {
  const std::vector<SaveStore::File> ones = copies_of(sav);
  if (ones.empty())
    return;
  const bool open = opened == sav;
  const std::string label = (open ? "Hide older copies" : "Older copies (" + std::to_string(ones.size()) + ")");
  if (tap((label + "###copies").c_str(), inner))
    opened = open ? fs::path() : sav;
  if (!open)
    return;
  for (const SaveStore::File &copy : ones) {
    ImGui::PushID(copy.name.c_str());
    ImGui::Dummy(ImVec2(0, UI_px(2)));
    ImGui::TextWrapped("%s", copy_label(copy.path).c_str());
    if (tap("Restore", half_of(inner), !in_use(sav))) {
      store->restore(copy.path, message);
      noted = sav;
      stale = true;
    }
    ImGui::SameLine();
    if (tap("Delete", half_of(inner))) {
      chosen = copy.path;
      asked = copy_label(copy.path);
      popup = "Delete copy";
    }
    ImGui::PopID();
  }
  if (ones.size() > 1 && tap("Delete all older copies", inner)) {
    chosen = sav;
    asked = title;
    popup = "Delete all copies";
  }
}

bool begin_dialog(SDL_Window *win, const char *name, const char *title) {
  const SDL_FRect s = mobile::safe_area(win);
  ImGui::SetNextWindowPos(ImVec2(s.x + s.w * 0.5f, s.y + s.h * 0.04f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
  ImGui::SetNextWindowSize(ImVec2(std::min(s.w * 0.92f, UI_px(380)), 0));
  if (!ImGui::BeginPopupModal(name, nullptr,
                              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize))
    return false;
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(UI_Accent(1.0f)), "%s", title);
  ImGui::Dummy(ImVec2(0, UI_px(4)));
  return true;
}

bool answer(const char *yes) {
  ImGui::Dummy(ImVec2(0, UI_px(4)));
  const float width = half_of(ImGui::GetContentRegionAvail().x);
  const bool agreed = tap(yes, width);
  ImGui::SameLine();
  if (tap("Cancel", width) || agreed)
    ImGui::CloseCurrentPopup();
  return agreed;
}

void draw_dialogs(SDL_Window *win) {
  if (begin_dialog(win, "Rename save", "Rename save")) {
    ImGui::SetNextItemWidth(-1);
    const bool enter = ImGui::InputText("##name", new_name, sizeof(new_name), ImGuiInputTextFlags_EnterReturnsTrue);
    const bool agreed = answer("Rename");
    if (agreed || enter) {
      const fs::path renamed = chosen.parent_path() / (std::string(new_name) + ".sav");
      noted = store->rename(chosen, new_name, message) ? renamed : chosen;
      stale = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  if (begin_dialog(win, "Delete save", "Delete this save?")) {
    ImGui::TextWrapped("%s", asked.c_str());
    faded("A copy is kept under Older copies.");
    if (answer("Delete")) {
      noted = chosen;
      store->remove(chosen, message);
      stale = true;
    }
    ImGui::EndPopup();
  }
  if (begin_dialog(win, "Delete copy", "Delete this copy for good?")) {
    ImGui::TextWrapped("%s", asked.c_str());
    if (answer("Delete")) {
      noted = store->restore_target(chosen);
      store->erase_backup(chosen, message);
      stale = true;
    }
    ImGui::EndPopup();
  }
  if (begin_dialog(win, "Delete all copies", "Delete all older copies for good?")) {
    ImGui::TextWrapped("%s", asked.c_str());
    if (answer("Delete all")) {
      bool all = true;
      for (const SaveStore::File &copy : copies_of(chosen))
        all = store->erase_backup(copy.path, message) && all;
      if (all)
        message = "Older copies deleted";
      noted = chosen;
      stale = true;
    }
    ImGui::EndPopup();
  }
}

void draw_cards(SDL_Window *win, float width) {
  const char *popup = nullptr;
  if (saves.empty())
    ImGui::TextWrapped("No saves yet. Play a game that saves and it will show up here.");
  for (const SaveStore::File &f : saves) {
    const bool used = in_use(f.path), linked = !f.game.empty();
    const std::string title = pretty(linked ? f.game : f.name);
    ImGui::PushID(f.name.c_str());
    const float inner = begin_card(width);
    ImGui::PushStyleColor(ImGuiCol_Text, UI_Accent(1.0f));
    ImGui::TextWrapped("%s", title.c_str());
    ImGui::PopStyleColor();
    const std::string date = saved_at(f.path);
    faded(kilobytes(f.size) + (date.empty() ? "" : ", saved " + date));
    if (linked && f.path.stem().string() != fs::path(f.game).stem().string())
      faded("File: " + f.name);
    if (!linked)
      faded("Not linked to a game yet");
    if (used)
      faded("This game is running, so its save is locked.");
    if (tap("Export", half_of(inner))) {
      chosen = noted = f.path;
      Dialog_open(Pick::ListExport, win, (fs::path(g_ui.rom_dir) / f.name).string());
    }
    ImGui::SameLine();
    if (tap("Replace", half_of(inner), !used && linked)) {
      chosen = noted = f.path;
      Dialog_open(Pick::ListImport, win);
    }
    if (tap("Rename", half_of(inner), !used)) {
      chosen = f.path;
      std::snprintf(new_name, sizeof(new_name), "%s", f.path.stem().string().c_str());
      popup = "Rename save";
    }
    ImGui::SameLine();
    if (tap("Delete", half_of(inner), !used)) {
      chosen = f.path;
      asked = title;
      popup = "Delete save";
    }
    draw_copies(f.path, title, inner, popup);
    note(f.path);
    end_card(width);
    ImGui::PopID();
  }

  std::vector<fs::path> gone;
  for (const SaveStore::File &copy : backups) {
    const fs::path target = store->restore_target(copy.path);
    const bool listed = std::any_of(saves.begin(), saves.end(),
                                    [&](const SaveStore::File &f) { return f.path == target; });
    if (!listed && std::find(gone.begin(), gone.end(), target) == gone.end())
      gone.push_back(target);
  }
  if (!gone.empty()) {
    ImGui::Dummy(ImVec2(0, UI_px(6)));
    ImGui::TextUnformatted("Deleted saves");
  }
  for (const fs::path &target : gone) {
    const std::string title = pretty(target.filename().string());
    ImGui::PushID(target.string().c_str());
    const float inner = begin_card(width);
    ImGui::TextWrapped("%s", title.c_str());
    draw_copies(target, title, inner, popup);
    note(target);
    end_card(width);
    ImGui::PopID();
  }

  if (popup)
    ImGui::OpenPopup(popup);
  draw_dialogs(win);
}
#else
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
#endif
} // namespace

void SavesTab_set(SaveStore *s, const std::vector<std::string> &used) {
  store = s;
  running = used;
  message.clear();
  stale = true;
#ifdef LEARNBOY_MOBILE
  noted.clear();
  opened.clear();
#endif
}

void SavesTab_draw(SDL_Window *win, float width) {
  if (!store) {
    ImGui::TextDisabled("Saves are not available.");
    return;
  }
  refresh();
  ImGui::Text("Your saves");
#ifdef LEARNBOY_MOBILE
  ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
  ImGui::TextDisabled("Use Export to copy a save out of the app.");
  ImGui::PopTextWrapPos();
  const bool on_card = std::any_of(saves.begin(), saves.end(),
                                   [](const SaveStore::File &f) { return f.path == noted; }) ||
                       std::any_of(backups.begin(), backups.end(), [](const SaveStore::File &f) {
                         return store->restore_target(f.path) == noted;
                       });
  if (!message.empty() && !on_card)
    ImGui::TextWrapped("%s", message.c_str());
  ImGui::Dummy(ImVec2(0, 6));
  draw_cards(win, width);
#else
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
#endif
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
