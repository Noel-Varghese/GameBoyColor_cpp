#include "CheatWin.h"
#include "UI.h"
#include "../CheatEngine/CheatManager.h"
#include "imgui.h"
#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif
#include <algorithm>
#include <cstdio>
#include <filesystem>

namespace {
  const ImVec4 kGood(0.45f, 0.86f, 0.56f, 1.0f);
  const ImVec4 kBad(1.0f, 0.46f, 0.46f, 1.0f);
  const char *const kDeletePopup = "Delete cheat?";

  bool toggleSwitch(const char *id, bool on) {
    const float h = ImGui::GetFrameHeight() - 1.0f, w = h * 1.8f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool shown = clicked ? !on : on;
    if (ImGui::IsItemHovered())
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    const float r = h * 0.5f;
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h),
		      shown ? ImGui::GetColorU32(ImGuiCol_CheckMark) : IM_COL32(62, 62, 70, 255), r);
    dl->AddCircleFilled(ImVec2(shown ? p.x + w - r : p.x + r, p.y + r), r - 2.5f,
			shown ? IM_COL32(20, 20, 22, 255) : IM_COL32(200, 200, 205, 255));
    return clicked;
  }


  void typeBadge(CheatType type) {
    const char *label = CheatType_name(type);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const ImVec2 text = ImGui::CalcTextSize(label);
    const float w = text.x + 14.0f, h = ImGui::GetFrameHeight();
    const ImU32 fill = type == CheatType::Gamegenie ? IM_COL32(125, 90, 210, 110)
      : IM_COL32(45, 125, 200, 110);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fill, h * 0.5f);
    dl->AddText(ImVec2(p.x + 7.0f, p.y + (h - text.y) * 0.5f), IM_COL32(238, 238, 244, 255), label);
    ImGui::Dummy(ImVec2(w, h));
  }

  float pairWidth(const char *a, const char *b) {
    const ImGuiStyle &s = ImGui::GetStyle();
    return ImGui::CalcTextSize(a).x + ImGui::CalcTextSize(b).x + 4.0f * s.FramePadding.x + s.ItemSpacing.x;
  }

  void cellText(const char *text, bool dimmed) {
    ImGui::AlignTextToFramePadding();
    if (dimmed)
      ImGui::TextDisabled("%s", text);
    else
      ImGui::TextUnformatted(text);
  }

  void wrapped(const ImVec4 &color, const std::string &text) {
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextColored(color, "%s", text.c_str());
    ImGui::PopTextWrapPos();
  }
} // namespace

void CheatWindow::resetForm() {
  editing_ = 0;
  code_[0] = '\0';
  desc_[0] = '\0';
}

void CheatWindow::startEdit(const Cheat &cheat) {
  editing_ = cheat.id;
  std::snprintf(code_, sizeof(code_), "%s", cheat.cc.txt.c_str());
  std::snprintf(desc_, sizeof(desc_), "%s", cheat.desc.c_str());
  status_.clear();
  focusCode_ = true;
}

void CheatWindow::commit(const CheatManager &cheats, const char *done) {
  statusBad_ = !cheats.save();
  status_ = statusBad_ ? "Could not write the cheat file, changes will be lost on exit" : done;
}

void CheatWindow::draw(CheatManager &cheats, const std::string &game) {
  focused_ = false;
  if (!open_)
    return;
  if (cheats.path() != file_) { 
    file_ = cheats.path();
    resetForm();
    status_.clear();
    deleting_ = 0;
  }
  if (editing_ && !cheats.find(editing_))
    resetForm();

  const ImGuiViewport *vp = ImGui::GetMainViewport();
  const ImVec2 size(std::max(360.0f, std::min(UI_px(620), vp->WorkSize.x - 24.0f)),
                    std::max(340.0f, std::min(UI_px(500), vp->WorkSize.y - 24.0f)));
  ImGui::SetNextWindowSize(size, ImGuiCond_Appearing);
  ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  if (ImGui::Begin("Cheats", &open_, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
    const bool busy = ImGui::IsAnyItemActive() || deleting_ != 0;
    focused_ = deleting_ != 0 || ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    drawHeader(cheats, game);
    const float editor = ImGui::GetFrameHeightWithSpacing() * 3.0f +
                         ImGui::GetTextLineHeightWithSpacing() * 4.0f + 12.0f;
    drawList(cheats, std::max(80.0f, ImGui::GetContentRegionAvail().y - editor));
    drawEditor(cheats);
    drawDeleteConfirm(cheats);

    if (focused_ && !busy && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
      open_ = false;
#ifdef LEARNBOY_MOBILE
    mobile::drag_scroll();
#endif
  }
  ImGui::End();
  if (!open_)
    focused_ = false;
}

void CheatWindow::drawHeader(CheatManager &cheats, const std::string &game) {
  cellText(game.c_str(), false);
  ImGui::SameLine();
  const size_t total = cheats.list().size(), on = cheats.enabled_count();
  char count[48];
  std::snprintf(count, sizeof(count), "%d cheat%s, %d on", (int)total, total == 1 ? "" : "s", (int)on);
  cellText(count, true);

  const float buttons = pairWidth("All on", "All off");
  ImGui::SameLine();
  const float room = ImGui::GetContentRegionAvail().x;
  if (room > buttons)
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + room - buttons);
  ImGui::BeginDisabled(on == total);
  if (ImGui::Button("All on")) {
    cheats.SetAllEnabled(true);
    commit(cheats, "All cheats on");
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  ImGui::BeginDisabled(on == 0);
  if (ImGui::Button("All off")) {
    cheats.SetAllEnabled(false);
    commit(cheats, "All cheats off");
  }
  ImGui::EndDisabled();
}

void CheatWindow::drawList(CheatManager &cheats, float height) {
  if (cheats.list().empty()) {
    ImGui::BeginChild("empty", ImVec2(0, height));
    ImGui::Spacing();
    ImGui::TextWrapped("No cheats for this game yet. Type or paste a Game Genie or GameShark code below.");
    ImGui::EndChild();
    return;
  }

  const ImGuiTableFlags flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_RowBg |
                                ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX;
  if (!ImGui::BeginTable("cheats", 5, flags, ImVec2(0, height)))
    return;
  ImGui::TableSetupScrollFreeze(0, 1);
  ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, UI_px(38));
  ImGui::TableSetupColumn("Description", ImGuiTableColumnFlags_WidthStretch);
  ImGui::TableSetupColumn("Code", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("000-000-000").x);
  ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, ImGui::CalcTextSize("Game Genie").x + 14.0f);
  ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed, pairWidth("Edit", "Delete"));
  ImGui::TableHeadersRow();

  uint32_t toggled = 0;
  bool toggled_on = false;
  for (const Cheat &c : cheats.list()) {
    ImGui::PushID((int)c.id);
    ImGui::TableNextRow(0, ImGui::GetFrameHeight() + 6.0f);

    ImGui::TableNextColumn();
    if (toggleSwitch("on", c.en)) {
      toggled = c.id;
      toggled_on = !c.en;
    }
    ImGui::TableNextColumn();
    cellText(c.desc.empty() ? "Untitled cheat" : c.desc.c_str(),
             !c.en || c.desc.empty());
    if (ImGui::IsItemHovered() && !c.desc.empty())
      ImGui::SetTooltip("%s", c.desc.c_str());
    ImGui::TableNextColumn();
    cellText(c.cc.txt.c_str(), !c.en);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", CheatCode_desc(c.cc).c_str());
    ImGui::TableNextColumn();
    typeBadge(c.cc.type);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("%s", CheatCode_desc(c.cc).c_str());
    ImGui::TableNextColumn();
    if (ImGui::Button("Edit"))
      startEdit(c);
    ImGui::SameLine();
    if (ImGui::Button("Delete")) {
      deleting_ = c.id;
      askDel_ = true;
    }
    ImGui::PopID();
  }
#ifdef LEARNBOY_MOBILE
  mobile::drag_scroll();
#endif
  ImGui::EndTable();

  if (toggled) {
    cheats.SetEnabled(toggled, toggled_on);
    commit(cheats, toggled_on ? "Cheat on" : "Cheat off");
  }
}


void CheatWindow::drawEditor(CheatManager &cheats) {
  ImGui::Separator();
  ImGui::TextUnformatted(editing_ ? "Edit cheat" : "Add cheat");

  const float width = ImGui::GetContentRegionAvail().x;
  if (focusCode_) {
    ImGui::SetKeyboardFocusHere();
    focusCode_ = false;
  }
  ImGui::SetNextItemWidth(width);
  bool submit = ImGui::InputTextWithHint("##code", "Code, e.g. 010138CD or 003-849-F77", code_,
                                         sizeof(code_), ImGuiInputTextFlags_EnterReturnsTrue);

  
  CheatCode parsed;
  std::string error;
  const bool valid = CheatCode_parse(code_, parsed, error);
  if (code_[0] == '\0')
    ImGui::TextDisabled("6 or 9 digits = Game Genie, 8 digits = GameShark");
  else if (valid)
    wrapped(kGood, std::string(CheatType_name(parsed.type)) + ": " + CheatCode_desc(parsed));
  else
    wrapped(kBad, error);

  ImGui::SetNextItemWidth(width);
  if (ImGui::InputTextWithHint("##desc", "Description (optional)", desc_, sizeof(desc_),
                               ImGuiInputTextFlags_EnterReturnsTrue))
    submit = true;

  ImGui::BeginDisabled(!valid);
  if (ImGui::Button(editing_ ? "Save changes" : "Add cheat"))
    submit = true;
  ImGui::EndDisabled();
  if (editing_ || code_[0] || desc_[0]) {
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
      resetForm();
      status_.clear();
      return;
    }
  }
  if (!status_.empty()) {
    ImGui::SameLine();
    wrapped(statusBad_ ? kBad : kGood, status_);
  }
  ImGui::TextDisabled("Game keys are off while this window is selected. Click the game to play.");

  if (!submit || !valid)
    return;
  std::string why;
  const bool ok = editing_ ? cheats.update(editing_, code_, desc_, why)
                           : cheats.add(code_, desc_, why);
  if (!ok) {
    status_ = why;
    statusBad_ = true;
    return;
  }
  commit(cheats, editing_ ? "Changes saved" : "Cheat added");
  resetForm();
}


void CheatWindow::drawDeleteConfirm(CheatManager &cheats) {
  if (askDel_) { // opened here so the popup id matches the one below
    ImGui::OpenPopup(kDeletePopup);
    askDel_ = false;
  }
  if (!ImGui::BeginPopupModal(kDeletePopup, nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    return;
  const Cheat *c = cheats.find(deleting_);
  const bool gone = c == nullptr;
  if (c) {
    cellText(c->desc.empty() ? "Untitled cheat" : c->desc.c_str(), false);
    cellText(c->cc.txt.c_str(), true);
  }
  ImGui::Spacing();
  if (ImGui::Button("Delete", ImVec2(UI_px(100), 0))) {
    cheats.rmv(deleting_);
    commit(cheats, "Cheat deleted");
    deleting_ = 0;
    ImGui::CloseCurrentPopup();
  } else {
    ImGui::SameLine();
    if (ImGui::Button("Keep", ImVec2(UI_px(100), 0)) || gone) {
      deleting_ = 0;
      ImGui::CloseCurrentPopup();
    }
  }
  ImGui::EndPopup();
}
