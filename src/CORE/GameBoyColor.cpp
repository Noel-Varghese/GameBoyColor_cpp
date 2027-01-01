#include "GameBoyColor.h"
#include "../Log/logger.h"
#include "../SAVES/SaveStore.h"
#include "../STATE/StateStream.h"

GameBoyColor::GameBoyColor() = default;

int GameBoyColor::sgb_header_ones() {
  int ones = 0;
  uint16_t at = 0x104;
  for (int packet = 0; packet < 6; packet++) {
    uint8_t sum = 0;
    for (int i = 0; i < 14; i++, at++) {
      const uint8_t b = at <= 0x14F ? cart.read(at) : 0;
      sum = (uint8_t)(sum + b);
      ones += __builtin_popcount(b);
    }
    ones += __builtin_popcount(0xF1 + 2 * packet) + __builtin_popcount(sum);
  }
  return ones;
}

bool GameBoyColor::load(const std::string &path, const std::string &save_path) {
  SaveStore::Paths stored;
  if (save_path.empty() && saves)
    saves->open(path, save_slot, stored);
  if (!cart.load(path.c_str(), save_path.empty() ? stored.sav : save_path))
    return false;
  cart.print_info();

  const HwModel hw = model_forced ? forced_model
                     : (!force_dmg && cart.is_cgb()) ? HwModel::CGB
                                                     : HwModel::DMG;
  if (force_dmg && !model_forced)
    Log_INFO("Forcing DMG (original Game Boy) mode");
  model_ = &ModelFind(hw);
  const bool hwCGB = model().CGB_Hardware;
  const bool cgb = hwCGB && cart.is_cgb();
  Log_INFO(std::string("console model: ") + model().name + (hwCGB && !cgb ? " (DMG compat mode)" : ""));

  bus.init(&cart, cgb);
  bus.set_cheats(&cheats);
  if (load_cheats)
    cheats.load(CheatManager::path_for_rom(path));
  else
    cheats.clear();
  timer.init();
  speed_countdown = speed_freeze = 0;
  half_dot = 0;
  if (model().SuperGameBoy)
    timer.set_sgb_boot_div(sgb_header_ones());
  ppu.boot(cgb, hwCGB);
  apu.shutdown();
  apu.init(hwCGB);
  joypad.init();
  cpu.set_model(cgb ? GBModel::CGB : GBModel::DMG);
  cpu.reset();
  frame_cycle = 0;
  total_dots = 0;

  rom_ = path;
  state_ = !stored.states.empty() ? stored.states : save_path.empty() ? path : save_path;
  if (!stored.sav.empty())
    saves->remember_size(stored.sav, cart.ram_size());
  return true;
}

void GameBoyColor::unload() {
  cart.Unload();
  apu.shutdown();
  rom_.clear();
  state_.clear();
  save_slot = 1;
}

bool GameBoyColor::step() {
  if (bus.link_waiting() && !bus.link_resume())
    return true;
  return cpu.step();
}

bool GameBoyColor::frame_done() {
  const bool vblank = ppu.consumeFrameReady();
  if (!vblank && frame_cycle < kDotsPerFrame)
    return false;
  frame_cycle = 0; // keep the leftover cycles
  bus.apply_ram_cheats();
  return true;
}

void GameBoyColor::begin_speed_switch(bool cpuWillPause) {
  if (bus.double_speed()) {
    bus.toggle_speed();
    speed_freeze = cpuWillPause ? 5 : 0;
  } else {
    speed_countdown = 6;
    speed_freeze = cpuWillPause ? 5 : 1;
  }
}

void GameBoyColor::advance(uint8_t clocks) {
  if (speed_countdown) {
    if (clocks > speed_countdown) {
      const uint8_t first = speed_countdown;
      speed_countdown = 0;
      advance(first);
      bus.toggle_speed();
      clocks = (uint8_t)(clocks - first);
    } else {
      speed_countdown = (uint8_t)(speed_countdown - clocks);
      if (!speed_countdown)
        bus.toggle_speed();
    }
  }
  apu.begin_step();
  timer.tick(clocks);
  if (speed_freeze) {
    if (speed_freeze >= clocks) {
      speed_freeze = (uint8_t)(speed_freeze - clocks);
      return;
    }
    clocks = (uint8_t)(clocks - speed_freeze);
    speed_freeze = 0;
  }
  const uint32_t halves = bus.double_speed() ? clocks : clocks * 2u;
  half_dot += halves;
  const uint8_t dots = (uint8_t)(half_dot >> 1);
  half_dot &= 1;
  frame_cycle += dots;
  total_dots += dots;
  bus.decay_data_bus(halves);
  dma_paid = 0;
  ppu.tick(halves);
  if (clocks > dma_paid && !cpu.is_stopped())
    bus.DMA_tick((uint8_t)(clocks - dma_paid));
  cart.tick(dots);
  apu.tick(dots);
  if (bus.plugged())
    bus.serve_link(total_dots);
}

void GameBoyColor::catch_up_dma(uint32_t halfDots) {
  const uint32_t clocks = bus.double_speed() ? halfDots : halfDots / 2;
  if (clocks > dma_paid && !cpu.is_stopped()) {
    bus.DMA_tick((uint8_t)(clocks - dma_paid));
    dma_paid = (uint8_t)clocks;
  }
}

bool GameBoyColor::dma_blocks_sprites(uint32_t halfDots) {
  const uint32_t clocks = bus.double_speed() ? halfDots : halfDots / 2;
  return bus.DMA_blocks_sprites(clocks > dma_paid ? clocks - dma_paid : 0);
}

void GameBoyColor::state(StateStream &s) {
  s.io(frame_cycle); // no range check: any value is safe, it only times the next frame
  s.io(speed_countdown, 0, 6);
  s.io(speed_freeze, 0, 5);
  s.io(half_dot);
}
