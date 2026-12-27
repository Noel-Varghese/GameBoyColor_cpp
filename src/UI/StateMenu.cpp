#include "StateMenu.h"
#include "AppState.h"
#include "UI.h"
#include "../Cartridge/Cartridge.h"
#include "../STATE/SaveState.h"
#include "imgui.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <ctime>
#include <filesystem>
#include <vector>

namespace {

const char *const kWindowId = "##save_states";
const char *const kConfirmId = "##confirm_slot";
constexpr float kGap = 12.0f;
constexpr float kMinCardWidth = 170.0f;
constexpr float kSmallestCardWidth = 150.0f; 
constexpr float kCardPad = 8.0f;
constexpr float kCardRounding = 12.0f;

struct Card {
  savestate::SlotInfo info;
  SDL_Texture *preview = nullptr;
};

bool open_ = false;
bool closing = false; 
bool stale = true;
StateMenuMode mode = StateMenuMode::Save;
std::vector<Card> cards;
StateRequest confirm;
  
void freeCards() {
  for (Card &c : cards)
    if (c.preview)
      SDL_DestroyTexture(c.preview);
  cards.clear();
}

void readCards(SDL_Renderer *ren, Cartridge &cart, const std::string &rom) {
  freeCards();
  for (int slot = 1; slot <= savestate::kSlotCount; slot++) {
    Card c;
    c.info = savestate::inspect(cart, rom, slot);
    if (!c.info.thumbnail.empty()) {
      c.preview = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC,
                                    savestate::kThumbW, savestate::kThumbH);
      if (c.preview) {
        SDL_UpdateTexture(c.preview, nullptr, c.info.thumbnail.data(),
                          savestate::kThumbW * (int)sizeof(uint32_t));
        SDL_SetTextureScaleMode(c.preview, SDL_SCALEMODE_NEAREST);
      }
    }
    cards.push_back(std::move(c));
  }
  stale = false;
}

std::string timeText(int64_t unixSeconds) {
  const std::time_t t = (std::time_t)unixSeconds;
  const std::tm *local = std::localtime(&t);
  char buf[32] = "";
  if (local)
    std::strftime(buf, sizeof(buf), "%d %b %Y, %H:%M", local);
  return buf;
}


void cardText(ImDrawList *dl, ImVec2 pos, float width, ImU32 color, const std::string &text) {
  dl->PushClipRect(pos, ImVec2(pos.x + width, pos.y + ImGui::GetTextLineHeight()), true);
  dl->AddText(pos, color, text.c_str());
  dl->PopClipRect();
}


float cardTextHeight() { return 8 + 3 * (ImGui::GetTextLineHeight() + 3) + 4; }


void drawCard(const Card &card, float width, StateRequest &request) {
  using savestate::SlotStatus;
  const savestate::SlotInfo &info = card.info;
  const bool used = info.status != SlotStatus::Empty;
  const bool saving = mode == StateMenuMode::Save;
  const bool canPick = saving || info.status == SlotStatus::Ready;
  const float text_h = ImGui::GetTextLineHeight();
  const float inner = width - 2 * kCardPad;
  const float preview_h = std::floor(inner * savestate::kThumbH / savestate::kThumbW);
  const float body_h = kCardPad + preview_h + cardTextHeight();
  const float height = body_h + ImGui::GetFrameHeight() + kCardPad;

  ImGui::PushID(info.slot);
  ImGui::BeginGroup();
  const ImVec2 p = ImGui::GetCursorScreenPos();
  const ImVec2 end(p.x + width, p.y + height);
  ImDrawList *dl = ImGui::GetWindowDrawList();

 
  const bool picked = ImGui::InvisibleButton("pick", ImVec2(width, body_h)) && canPick;
  const bool over = ImGui::IsItemHovered();
  const bool lit = over && canPick;
  if (lit)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  if (over && !info.problem.empty())
    ImGui::SetTooltip("%s", info.problem.c_str());

  if (lit)
    UI_DrawGlow(dl, p, end, kCardRounding);
  dl->AddRectFilled(p, end, IM_COL32(28, 28, 31, 255), kCardRounding);
  dl->AddRect(p, end, lit ? UI_Accent(0.95f) : IM_COL32(60, 60, 66, 255), kCardRounding, 0, lit ? 2.0f : 1.0f);

  const ImVec2 a(p.x + kCardPad, p.y + kCardPad), b(a.x + inner, a.y + preview_h);
  if (card.preview) {
    const ImU32 tint = info.status == SlotStatus::Ready ? IM_COL32_WHITE : IM_COL32(255, 255, 255, 90);
    dl->AddImage((ImTextureID)(intptr_t)card.preview, a, b, ImVec2(0, 0), ImVec2(1, 1), tint);
  } else {
    dl->AddRectFilled(a, b, IM_COL32(18, 18, 20, 255), 6.0f);
    const char *none = used ? "No preview" : "Empty";
    const ImVec2 size = ImGui::CalcTextSize(none);
    dl->AddText(ImVec2(a.x + (inner - size.x) * 0.5f, a.y + (preview_h - size.y) * 0.5f),
                IM_COL32(130, 130, 138, 255), none);
  }

  const ImU32 bright = IM_COL32(240, 240, 240, 255), dim = IM_COL32(150, 150, 158, 255),
              warn = IM_COL32(240, 130, 110, 255);
  std::string title, detail;
  ImU32 title_color = bright;
  switch (info.status) {
  case SlotStatus::Empty:
    title = "Empty slot";
    title_color = dim;
    detail = saving ? "Click to save here" : "Nothing to load";
    break;
  case SlotStatus::Ready:
    title = info.title;
    detail = timeText(info.time);
    break;
  case SlotStatus::Incompatible:
    title = "Can't load this state";
    title_color = warn;
    detail = info.title.empty() ? "Hover for details" : info.title;
    break;
  case SlotStatus::Damaged:
    title = "Damaged file";
    title_color = warn;
    detail = "Hover for details";
    break;
  }
  float y = b.y + 8;
  cardText(dl, ImVec2(a.x + 2, y), inner - 4, UI_Accent(1.0f), "Slot " + std::to_string(info.slot));
  cardText(dl, ImVec2(a.x + 2, y += text_h + 3), inner - 4, title_color, title);
  cardText(dl, ImVec2(a.x + 2, y += text_h + 3), inner - 4, dim, detail);

  const float main_w = used ? std::floor((inner - 6) * 0.6f) : inner;
  ImGui::SetCursorScreenPos(ImVec2(a.x, p.y + body_h));
  ImGui::BeginDisabled(!canPick);
  const bool pressed = ImGui::Button(saving ? (used ? "Overwrite" : "Save") : "Load", ImVec2(main_w, 0));
  ImGui::EndDisabled();
  if (used) {
    ImGui::SameLine(0, 6);
    if (ImGui::Button("Delete", ImVec2(inner - main_w - 6, 0)))
      confirm = {StateRequest::Erase, info.slot};
  }
  if (picked || pressed) {
    if (!saving)
      request = {StateRequest::Load, info.slot};
    else if (used)
      confirm = {StateRequest::Save, info.slot};
    else
      request = {StateRequest::Save, info.slot};
  }

  ImGui::SetCursorScreenPos(p);
  ImGui::Dummy(ImVec2(width, height));
  ImGui::EndGroup();
  ImGui::PopID();
}


void modeButton(const char *label, StateMenuMode which, float width) {
  const bool active = mode == which;
  if (active)
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4(UI_Accent(0.35f)));
  if (ImGui::Button(label, ImVec2(width, 0)))
    mode = which;
  if (active)
    ImGui::PopStyleColor();
}


void drawHeader(Cartridge &cart, const std::string &rom) {
  const float width = ImGui::GetContentRegionAvail().x;
  const ImVec2 start = ImGui::GetCursorPos();
  std::string title = cart.GameTitle();
  if (title.empty())
    title = std::filesystem::path(rom).stem().string();

  ImGui::BeginGroup();
  ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(UI_Accent(1.0f)), "%s",
                     mode == StateMenuMode::Save ? "Save state" : "Load state");
  ImGui::TextDisabled("%s", title.c_str());
  ImGui::EndGroup();
  const ImVec2 below = ImGui::GetCursorPos();

  constexpr float button = 68.0f, gap = 4.0f, apart = 16.0f;
  const float buttons = 3 * button + gap + apart;
  const float text = std::max(ImGui::CalcTextSize("Save state").x, ImGui::CalcTextSize(title.c_str()).x);
  const bool beside = text + apart + buttons <= width; 
  if (beside)
    ImGui::SetCursorPos(ImVec2(start.x + width - buttons, start.y + 6));
  modeButton("Save", StateMenuMode::Save, button);
  ImGui::SameLine(0, gap);
  modeButton("Load", StateMenuMode::Load, button);
  ImGui::SameLine(0, apart);
  if (ImGui::Button("Close", ImVec2(button, 0)))
    closing = true;
  if (beside)
    ImGui::SetCursorPos(below);
  ImGui::Separator();
}

void drawGrid(StateRequest &request) {
  constexpr float inset = 8.0f; 
  ImGui::BeginChild("slots");
  const float avail = ImGui::GetContentRegionAvail().x - 2 * inset;
  const int columns = std::max(1, (int)((avail + kGap) / (kMinCardWidth + kGap)));
  float width = std::floor((avail - kGap * (columns - 1)) / columns);
 
  const float fixed = 2 * kCardPad + cardTextHeight() + ImGui::GetFrameHeight();
  const float preview = ImGui::GetContentRegionAvail().y - 2 * inset - fixed;
  const float tallest = std::floor(preview * savestate::kThumbW / savestate::kThumbH) + 2 * kCardPad;
  width = std::min(width, std::max(tallest, kSmallestCardWidth));
  const float row = columns * width + (columns - 1) * kGap;
  const float indent = inset + std::floor(std::max(0.0f, avail - row) / 2);
  ImGui::Dummy(ImVec2(0, 2));
  ImGui::Indent(indent);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(kGap, kGap));
  for (int i = 0; i < (int)cards.size(); i++) {
    if (i % columns)
      ImGui::SameLine();
    drawCard(cards[i], width, request);
  }
  ImGui::PopStyleVar();
  ImGui::Unindent(indent);
  ImGui::Dummy(ImVec2(0, inset));
  ImGui::EndChild();
}


void drawConfirm(StateRequest &request) {
  if (confirm.kind != StateRequest::None && !ImGui::IsPopupOpen(kConfirmId))
    ImGui::OpenPopup(kConfirmId);
  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  if (!ImGui::BeginPopupModal(kConfirmId, nullptr,
                              ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize |
                                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings))
    return;
  const bool erase = confirm.kind == StateRequest::Erase;
  ImGui::Text("%s slot %d?", erase ? "Delete" : "Overwrite", confirm.slot);
  ImGui::TextDisabled("%s", erase ? "The state and its preview are removed for good."
                                  : "The state already in this slot is replaced.");
  ImGui::Dummy(ImVec2(0, 4));
  bool done = false;
  if (ImGui::Button(erase ? "Delete" : "Overwrite", ImVec2(120, 0))) {
    request = confirm;
    done = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel", ImVec2(120, 0)) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    done = true;
  if (done || confirm.kind == StateRequest::None) {
    confirm = {};
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
}

} // namespace

void StateMenu_open(StateMenuMode which) {
  mode = which;
  open_ = true;
  closing = false;
  stale = true;
  confirm = {};
}

void StateMenu_close() {
  if (open_)
    closing = true;
  confirm = {};
}

bool StateMenu_isOpen() { return open_ && !closing; }

void StateMenu_refresh() { stale = true; }

StateRequest StateMenu_draw(SDL_Renderer *ren, Cartridge &cart, const std::string &rom) {
  StateRequest request;
  if (!open_) {
    if (!cards.empty())
      freeCards(); 
    return request;
  }
  const ImVec2 ds = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(ds.x * 0.5f, ds.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(ds.x - 24.0f, 800.0f), std::min(ds.y - 24.0f, 640.0f)));
  if (!ImGui::IsPopupOpen(kWindowId))
    ImGui::OpenPopup(kWindowId);

  const bool leaving = closing;
  ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                           ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
  if (leaving)
    flags |= ImGuiWindowFlags_NoBackground;
  if (ImGui::BeginPopupModal(kWindowId, nullptr, flags)) {
    if (leaving) {
      ImGui::CloseCurrentPopup();
    } else {
      if (stale)
        readCards(ren, cart, rom);
      drawHeader(cart, rom);
      drawGrid(request);
      const bool confirming = confirm.kind != StateRequest::None;
      drawConfirm(request);
      if (!confirming && ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        closing = true;
    }
    ImGui::EndPopup();
  }
  if (leaving)
    open_ = closing = false;
  return request;
}

void StateMenu_shutdown() {
  freeCards();
  open_ = closing = false;
}
