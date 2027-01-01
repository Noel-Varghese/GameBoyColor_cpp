#include "LinkedState.h"
#include "../Log/logger.h"
#include "../SAVES/SaveStore.h"
#include <algorithm>
#include <filesystem>

namespace fs = std::filesystem;
static constexpr int kPixels = 160 * 144;

void LinkedState::cable() {
  for (int i = 0; i < count(); i++) {
    const int other = i ^ 1;
    if (other < count()) {
      plugs_[i].other = &seat(other).bus;
      seat(i).bus.plug(&plugs_[i]);
    } else
      seat(i).bus.plug(nullptr);
  }
}

std::string LinkedState::save_for(const std::string &rom, int who) {
  const fs::path normal = fs::path(rom).replace_extension(".sav");
  auto canon = [](const fs::path &p) {
    std::error_code ec;
    const fs::path c = fs::weakly_canonical(p, ec);
    return ec ? p : c;
  };
  for (int i = 0; i < count(); i++)
    if (i != who && canon(seat(i).cart.SavePath()) == canon(normal))
      return fs::path(rom).replace_extension(".p" + std::to_string(who + 1) + ".sav").string();
  return "";
}

int LinkedState::slot_for(const std::string &rom, int who) {
  const uint64_t hash = SaveStore::hash_rom(rom);
  bool used[kMaxSeats + 2] = {};
  for (int i = 0; i < count(); i++)
    if (i != who && SaveStore::hash_rom(seat(i).rom_path()) == hash)
      used[seat(i).save_slot] = true;
  int slot = 1;
  while (used[slot])
    slot++;
  return slot;
}

bool LinkedState::add(const std::string &rom) {
  if (count() >= kMaxSeats)
    return false;
  const int who = count();
  auto console = std::make_unique<GameBoyColor>();
  console->force_dmg = first_.force_dmg;
  console->model_forced = first_.model_forced;
  console->forced_model = first_.forced_model;
  console->apu.set_headless(true);
  console->saves = first_.saves;
  std::string save;
  if (console->saves)
    console->save_slot = slot_for(rom, who);
  else
    save = save_for(rom, who);
  if (!console->load(rom, save))
    return false;
  console->apu.set_speed(speed_);

  if (!linked()) {
    time_ = seat(0).dots();
    done_[0] = 0;
    crashed_[0] = false;
    refresh_picture(0);
  }
  seats_.push_back(console.get());
  extra_.push_back(std::move(console));
  done_[who] = 0;
  crashed_[who] = false;
  refresh_picture(who);
  cable();
  select(who);
  return true;
}

bool LinkedState::load(int who, const std::string &rom) {
  GameBoyColor &console = seat(who);
  const int old_slot = console.save_slot;
  std::string save;
  if (console.saves) {
    if (rom != console.rom_path())
      console.save_slot = slot_for(rom, who);
  } else {
    const bool own = rom == console.rom_path() && console.state_path() != rom;
    save = own ? console.state_path() : save_for(rom, who);
  }
  if (!console.load(rom, save)) {
    console.save_slot = old_slot;
    return false;
  }
  done_[who] = 0;
  crashed_[who] = false;
  refresh_picture(who);
  return true;
}

bool LinkedState::remove(int who) {
  if (!linked() || who < 0 || who >= count())
    return false;
  GameBoyColor *gone = seats_[(size_t)who];
  if (!gone->cart.sav_ram())
    return false;
  GameBoyColor *focus = &active();
  focus->joypad.set(0);
  focus->apu.use_speaker(false);
  for (int i = who; i + 1 < count(); i++) {
    done_[i] = done_[i + 1];
    crashed_[i] = crashed_[i + 1];
    shown_[i].swap(shown_[i + 1]);
  }
  seats_.erase(seats_.begin() + who);
  if (gone == &first_)
    first_.unload();
  else
    extra_.erase(std::find_if(extra_.begin(), extra_.end(),
                              [gone](const std::unique_ptr<GameBoyColor> &e) { return e.get() == gone; }));
  const auto still = std::find(seats_.begin(), seats_.end(), focus);
  active_ = still != seats_.end() ? (int)(still - seats_.begin()) : std::min(who, count() - 1);
  cable();
  active().apu.use_speaker(true);
  active().apu.set_volume(volume_);
  return true;
}

bool LinkedState::close() {
  const GameBoyColor *keep = &active();
  for (int i = count() - 1; i >= 0 && linked(); i--)
    if (seats_[(size_t)i] != keep && !remove(i))
      return false;
  return true;
}

void LinkedState::reset() {
  active().joypad.set(0);
  active().apu.use_speaker(false);
  seats_.assign(1, &first_);
  extra_.clear();
  active_ = 0;
  first_.apu.set_headless(false);
  cable();
}

void LinkedState::select(int who) {
  if (who < 0 || who >= count() || who == active_)
    return;
  active().joypad.set(0);
  active().apu.use_speaker(false);
  active_ = who;
  active().apu.use_speaker(true);
  active().apu.set_volume(volume_);
}

void LinkedState::set_buttons(uint8_t mask) {
  for (int i = 0; i < count(); i++)
    seat(i).joypad.set(i == active_ ? mask : 0);
}

void LinkedState::set_speed(int percent) {
  speed_ = percent;
  for (int i = 0; i < count(); i++)
    seat(i).apu.set_speed(percent);
}

void LinkedState::set_volume(float v) {
  volume_ = v;
  active().apu.set_volume(v);
}

void LinkedState::run_frame() {
  constexpr uint64_t frame = GameBoyColor::kDotsPerFrame;
  for (;;) {
    int next = -1;
    for (int i = 0; i < count(); i++)
      if (!crashed_[i] && done_[i] < frame && (next < 0 || done_[i] < done_[next]))
        next = i;
    if (next < 0)
      break;
    GameBoyColor &console = seat(next);
    const uint64_t before = console.dots();
    if (!console.step()) {
      crashed_[next] = true;
      Log_ERROR("linked state: player " + std::to_string(next + 1) + " crashed");
      continue;
    }
    done_[next] += console.dots() - before;
    if (console.frame_done())
      refresh_picture(next);
  }
  for (int i = 0; i < count(); i++)
    if (!crashed_[i])
      done_[i] -= frame;
  time_ += frame;
}

uint64_t LinkedState::clock() const { return linked() ? time_ : seats_[0]->dots(); }

void LinkedState::refresh_picture(int who) {
  const uint32_t *px = seat(who).ppu.FrameBuffer();
  shown_[who].assign(px, px + kPixels);
}

std::string LinkedState::label(int who) {
  GameBoyColor &console = seat(who);
  std::string text = "P" + std::to_string(who + 1) + "  " + fs::path(console.rom_path()).stem().string();
  if (console.cart.has_battery())
    text += "  [" + fs::path(console.cart.SavePath()).filename().string() + "]";
  if (crashed_[who])
    text += "  CRASHED";
  return text;
}
