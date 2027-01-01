#include "LinkWindow.h"
#include "UI.h"
#include "../LINK/NetLink.h"
#include "imgui.h"
#ifdef LEARNBOY_MOBILE
#include "../../PLATFORM/Mobile.h"
#endif
#include <algorithm>
#include <string>
#include <vector>

static bool shown = false;
static char address[64] = "";
static std::vector<std::string> mine;
static std::vector<std::string> radios;

static void find_mine() {
  mine = NetLink::addresses();
  radios = NetLink::bluetooth_addresses();
}

void LinkWindow_open() {
  shown = true;
  find_mine();
}

void LinkWindow_draw(NetLink &net) {
  if (!shown)
    return;
  const ImVec2 screen = ImGui::GetIO().DisplaySize;
  ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(screen.x - 20.0f, UI_px(360)), 0.0f), ImGuiCond_Always);
  if (ImGui::Begin("Link with a friend", &shown, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings)) {
    const float wide = ImGui::GetContentRegionAvail().x;
    switch (net.state()) {
    case NetLink::State::Off:
      if (!net.problem().empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.45f, 0.40f, 1.0f));
        ImGui::TextWrapped("%s", net.problem().c_str());
        ImGui::PopStyleColor();
      }
      if (ImGui::Button("Host", ImVec2(wide, 0))) {
        find_mine();
        net.host();
      }
      ImGui::Separator();
      ImGui::TextUnformatted("Or join your friend:");
      ImGui::SetNextItemWidth(wide);
      {
        const bool enter = ImGui::InputTextWithHint("##address", "their address", address, sizeof(address),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
        if (ImGui::Button("Join", ImVec2(wide, 0)) || enter)
          net.join(address);
      }
      ImGui::Separator();
      ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
      ImGui::TextWrapped("Wi-Fi or hotspot: the host's IP address.");
      if (platform::bluetooth_supported())
        ImGui::TextWrapped("Bluetooth: the host's Bluetooth address.");
      ImGui::PopStyleColor();
      break;
    case NetLink::State::Hosting: {
      ImGui::TextWrapped("Waiting for your friend. They type one of these:");
      for (const std::string &one : mine)
        ImGui::BulletText("%s", one.c_str());
      const bool radio = net.bluetooth_ready() && !radios.empty();
      if (radio)
        for (const std::string &one : radios)
          ImGui::BulletText("%s   (Bluetooth)", one.c_str());
      if (mine.empty())
        ImGui::TextWrapped("No network found. Join a Wi-Fi or hotspot first.");
      if (!radio && platform::bluetooth_supported())
        ImGui::TextWrapped("Bluetooth is off or not found.");
      if (ImGui::Button("Stop", ImVec2(wide, 0)))
        net.close();
      break;
    }
    case NetLink::State::Connecting:
    case NetLink::State::Greeting:
      ImGui::TextWrapped("Connecting to %s...", net.friend_name().c_str());
      if (ImGui::Button("Cancel", ImVec2(wide, 0)))
        net.close();
      break;
    case NetLink::State::Connected:
      ImGui::TextWrapped("Connected to %s.", net.friend_name().c_str());
      ImGui::TextWrapped("Now use the game's own link menu (in Pokemon: the Cable Club).");
      if (ImGui::Button("Disconnect", ImVec2(wide, 0)))
        net.close();
      break;
    }
#ifdef LEARNBOY_MOBILE
    mobile::drag_scroll();
#endif
  }
  ImGui::End();
}
