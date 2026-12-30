#include "CPU.h"
#include "CPU_REG.h"
#include "../CORE/GameBoyColor.h"
#include "../HEART/heart.h"
#include "../JOYPAD/JOYPAD.h"
#include "../Cartridge/Cartridge.h"
#include "../TIMER/timer.h"
#include "../Memory/MemoryBus.h"
#include "../STATE/StateStream.h"
#include "../MODEL/Model.h"
#include "../Log/logger.h"
#include "../PPU/PPU.h"
#include <cstdio>
#include <string>


bool CPU::is_halted() { return halted || stopped; }

void CPU::set_model(GBModel m){
  model = m;
}


void CPU::setFlagz(bool z, bool n, bool h, bool c){//sets the Gameboy flag
  registers.F = (z ? FLAG_Z : 0) | (n ? FLAG_N : 0) | (h ? FLAG_H : 0) | (c ? FLAG_C : 0);
}

#include "CPU_INS.h"
/*
  the #include "CPU_INS.h" is put here as it means paste the file here if it was included with the other headers it would give error as some of the things are defined over here
 */

void CPU::reset(){
  // boots after executing boot rom registers
  // needed to put the emu in the correct state
  const ModelProfile& m = gb.model();
  const bool cgbMode = m.CGB_Hardware && gb.bus.cgb_mode();
  registers.AF = m.AF; 
  registers.BC = m.BC; 
  registers.DE = cgbMode ? m.deCGBmode : m.DE; 
  registers.HL = cgbMode ? m.hlCGBmode : m.HL;
  registers.SP = 0xFFFE;
  registers.PC = 0x0100;
  ime = false;
  ime_delay = 0;
  halted = false;
  HaltBug = false;
  stopped = false;
  locked = false;
  justHalted = false;
  pendingClocks = 0;
  speedPause = 0;
  Log_INFO(std::string("CPU reset, model: ") + m.name);
}

void CPU::state(StateStream &s) {
  s.io(registers.AF);
  s.io(registers.BC);
  s.io(registers.DE);
  s.io(registers.HL);
  s.io(registers.SP);
  s.io(registers.PC);
  s.io(current_opcode);
  s.io(cb_opcode);
  s.io(ime);
  s.io(ime_delay, 0, 2);
  s.io(halted);
  s.io(HaltBug);
  s.io(stopped);
  s.io(locked);
  s.io(justHalted);
  s.io(speedPause, 0, 0x20008);
}

std::string CPU::trace_line(uint16_t PC){
  char buff[128];
  snprintf(buff, sizeof(buff), "PC=%04X op=%02X %-12s AF=%04X BC=%04X DE=%04X HL=%04X SP=%04X",
           PC, current_opcode, instructions[current_opcode].dissassembler,
           registers.AF, registers.BC, registers.DE, registers.HL, registers.SP);
  return std::string(buff);
}


void CPU::CPU_fetch() {
  uint16_t address = registers.PC;
  if (HaltBug) {
    HaltBug = false;
  } else {
    registers.PC++;
  }
  current_opcode = mem_read(address);
  current_exec = instructions[current_opcode].exe;
}

bool CPU::CPU_execute(){
  if(!current_exec){
    char buff[64];
    snprintf(buff, sizeof(buff), "UNKNOWN OPCODE %02X AT PC=%04X",
	     current_opcode, (unsigned)(uint16_t)(registers.PC - 1));
    Log_ERROR(std::string(buff));
    locked = true;
  }
  else
    (this->*current_exec)();
  return true;
}

uint8_t CPU::pendingInterrupts() { // determines which interrupts are currently requesting CPU time
  //0xFFFF is IE(interrupt enable) 0xFF0F is IF(interrupt flag)
  return gb.bus.read(0xFFFF) & gb.bus.read(0xFF0F) & 0x1F;
}

void CPU::ServiceInterrupts() {//services one interrupt
  uint8_t bits = 0;
  /*
    Gameboy interuupt priority
   1. V-Blank
   2.  LCD STAT
   3. Timer
   4. Serial
   5. Joypad
   */
  mem_read(registers.PC);
  oam_bug_idu(registers.PC);
  cpu_idle();
  cpu_idle();
  oam_bug_idu(registers.SP);
  mem_write(--registers.SP, (uint8_t)(registers.PC >> 8));
  uint8_t queue = gb.bus.read(0xFFFF);
  if (registers.SP == 0xFF10) {
    registers.SP--;
    cpu_sync();
    queue &= gb.bus.read(0xFF0F);
    gb.bus.write(0xFF0F, (uint8_t)(registers.PC & 0xFF));
    pendingClocks = 4;
  } else {
    mem_write(--registers.SP, (uint8_t)(registers.PC & 0xFF));
    queue &= gb.bus.read(0xFF0F);
  }
  queue &= 0x1F;
  if (queue) {
    while (!(queue & (1 << bits)))
      bits++;
    cpu_run(pendingClocks - 2);
    pendingClocks = 2;
    gb.bus.write(0xFF0F, (uint8_t)(gb.bus.read(0xFF0F) & ~(1 << bits)));
    registers.PC = (uint16_t)(0x40 + 8 * bits);
  } else {
    registers.PC = 0x0000;
  }
  ime = false;
}

bool CPU::CPU_cycle() {
  if (locked) {
    cpu_run(4);
    return true;
  }
  if (stopped) {
    if (gb.joypad.consume_wake())
      stopped = false;
    else {
      cpu_run(4);
      return true;
    }
  }
  const bool cgbHardware = gb.model().CGB_Hardware;
  if (halted && !cgbHardware && !justHalted)
    cpu_run(2);
  const uint8_t pending = pendingInterrupts();
  if (halted)
    cpu_run((cgbHardware || justHalted) ? 4 : 2);
  justHalted = false;

  if (speedPause) {
    speedPause -= 4;
    if (speedPause <= 0 || pending) {
      speedPause = 0;
      if (!pending)
        halted = false;
    }
  }
  if (halted) {
    if (!pending)
      return true;
    halted = false;
    gb.bus.hdma_wake();
    gb.bus.DMA_tick(4);
  }
  if (ime && pending) {//service the interupt
    ServiceInterrupts();
    return true;
  }
  [[maybe_unused]] const uint16_t PC = registers.PC;
  CPU_fetch();
  if (gb.bus.hdma_pending())
    gb.bus.hdma_run();
#ifdef CPU_TRACE//the per-instruction trace is OFF by default now. In debug builds it printed ~100,000 lines/second, which made the whole emulator (frames AND sound) lag. Build with -DCPU_TRACE to get it back.
  LOG_DEBUG(trace_line(PC));
  #endif
  bool ok = CPU_execute();
  if(ime_delay && --ime_delay == 0) ime = true;
  return ok;
}

bool CPU::step() {
  const bool ok = CPU_cycle();
  cpu_sync();
  return ok;
}

void CPU::cpu_nop() {} //0x00
void CPU::cpu_LD_BC_nn() { registers.BC = fetch16(); } //0x01
void CPU::cpu_LD_BC_A() { mem_write(registers.BC, registers.A); } //0x02
void CPU::cpu_INC_BC() {
  oam_bug_idu(registers.BC);
  registers.BC++;
  cpu_idle();
} //0x03
void CPU::cpu_INC_B() {
  INC8(dest_r8());
} //0x04
void CPU::cpu_DEC_B() {
  DEC8(dest_r8());
} //0x05
void CPU::cpu_LD_B_n() { set_r8(dest_r8(), fetch8()); } //0x06
void CPU::cpu_RLCA() {ROTATE_RLCA();} //0x07
void CPU::cpu_LD_a16_SP() {
  uint16_t address = fetch16();
  mem_write(address, registers.SP & 0xFF);
  mem_write(address+1, registers.SP >> 8);
} //0x08
void CPU::cpu_ADD_HL_BC() {ALU_ADD_HL(registers.BC);}//0x09
void CPU::cpu_LD_A_BC() {registers.A = mem_read(registers.BC);} //0x0A
void CPU::cpu_DEC_BC() {
  oam_bug_idu(registers.BC);
  registers.BC--;
  cpu_idle();
} //0x0B
void CPU::cpu_INC_C() {INC8(dest_r8());} //0x0C
void CPU::cpu_DEC_C() {DEC8(dest_r8());} //0x0D
void CPU::cpu_LD_C_n() {set_r8(dest_r8(), fetch8());} //0x0E
void CPU::cpu_RRCA() {ROTATE_RRCA();} //0x0F
void CPU::cpu_STOP_n() {
  /*
    The Game Boy Color supports two CPU speeds:
    Mode        	CPU frequency
    Normal speed	4.194304 MHz
    Double speed	8.388608 MHz

    When software requests a speed switch using the KEY1 register (FF4D), the hardware doesn't switch instantaneously. There is a transition period.
  */
  cpu_sync();
  const bool waiting = pendingInterrupts() != 0;
  gb.bus.write(0xFF04, 0);
  gb.timer.hold_div(waiting ? 0 : 4, ime ? 0 : 4);
  gb.bus.hdma_halt();
  if (!waiting) {
    fetch8();
    cpu_run(1);
    pendingClocks -= 1;
  }
  stopped = true;
  cpu_sync();
  if (gb.bus.speed_switch()) {
    stopped = false;
    gb.begin_speed_switch(!waiting);
    gb.bus.hdma_wake();
    gb.bus.DMA_tick(4);
    if (!waiting) {
      halted = true;
      justHalted = true;
      speedPause = 0x20008;
      gb.bus.hdma_halt();
    }
    return;
  }
} //0x10
void CPU::cpu_LD_DE_nn() {registers.DE = fetch16();} //0x11
void CPU::cpu_LD_DE_A() {mem_write(registers.DE, registers.A);} //0x12
void CPU::cpu_INC_DE() {
  oam_bug_idu(registers.DE);
  registers.DE++;
  cpu_idle();
} //0x13
void CPU::cpu_INC_D() {INC8(dest_r8());} //0x14
void CPU::cpu_DEC_D() {DEC8(dest_r8());} //0x15
void CPU::cpu_LD_D_n() {set_r8(dest_r8(), fetch8());} //0x16
void CPU::cpu_RLA() {ROTATE_RLA();} //0x17
void CPU::cpu_JR_n() {JR(true);} //0x18
void CPU::cpu_ADD_HL_DE() {ALU_ADD_HL(registers.DE);} //0x19
void CPU::cpu_LD_A_DE() {registers.A = mem_read(registers.DE);} //0x1A
void CPU::cpu_DEC_DE() {
  oam_bug_idu(registers.DE);
  registers.DE--;
  cpu_idle();
} //0x1B
void CPU::cpu_INC_E() {INC8(dest_r8());} //0x1C
void CPU::cpu_DEC_E() {DEC8(dest_r8());} //0x1D
void CPU::cpu_LD_E_n() {set_r8(dest_r8(), fetch8());} //0x1E
void CPU::cpu_RRA() {ROTATE_RRA();} //0x1F
void CPU::cpu_JR_NZ_n() {JR(cond());} //0x20
void CPU::cpu_LD_HL_nn() {registers.HL = fetch16();} //0x21
void CPU::cpu_LD_HL_A_INC() {
  mem_write(registers.HL++,
	    registers.A);
} //0x22
void CPU::cpu_INC_HL() {
  oam_bug_idu(registers.HL);
  registers.HL++;
  cpu_idle();
} //0x23
void CPU::cpu_INC_H() {INC8(dest_r8());} //0x24
void CPU::cpu_DEC_H() {DEC8(dest_r8());} //0x25
void CPU::cpu_LD_H_n() {
  set_r8(dest_r8(), fetch8());} //0x26
void CPU::cpu_DAA() {ALU_DAA();} //0x27
void CPU::cpu_JR_Z_n() {JR(cond());} //0x28
void CPU::cpu_ADD_HL_HL() {ALU_ADD_HL(registers.HL);} //0x29
void CPU::cpu_LD_A_HL_INC() {registers.A = mem_read(registers.HL++, true);} //0x2A
void CPU::cpu_DEC_HL() {
  oam_bug_idu(registers.HL);
  registers.HL--;
  cpu_idle();
} //0x2B
void CPU::cpu_INC_L() {INC8(dest_r8());} //0x2C
void CPU::cpu_DEC_L() {DEC8(dest_r8());} //0x2D
void CPU::cpu_LD_L_n() {set_r8(dest_r8(), fetch8());} //0x2E
void CPU::cpu_CPL() {
  registers.A = ~registers.A;
  setFlagz(flag_z(), true, true, flag_c());
} //0x2F
void CPU::cpu_JR_NC_n() {JR(cond());} //0x30
void CPU::cpu_LD_SP_nn() {registers.SP = fetch16();} //0x31
void CPU::cpu_LD_HL_A_DEC() {
  mem_write(registers.HL--,
	    registers.A);
} //0x32
void CPU::cpu_INC_SP() {
  oam_bug_idu(registers.SP);
  registers.SP++;
  cpu_idle();
} //0x33
void CPU::cpu_INC_HL_MEM() {INC8(dest_r8());} //0x34
void CPU::cpu_DEC_HL_MEM() {DEC8(dest_r8());} //0x35
void CPU::cpu_LD_HL_n() {
  set_r8(dest_r8(), fetch8());
} //0x36
void CPU::cpu_SCF() {setFlagz(flag_z(), false, false, true);} //0x37
void CPU::cpu_JR_C_n() {JR(cond());} //0x38
void CPU::cpu_ADD_HL_SP() {ALU_ADD_HL(registers.SP);} //0x39
void CPU::cpu_LD_A_HL_DEC() {registers.A = mem_read(registers.HL--, true);} //0x3A
void CPU::cpu_DEC_SP() {
  oam_bug_idu(registers.SP);
  registers.SP--;
  cpu_idle();
} //0x3B
void CPU::cpu_INC_A() {INC8(dest_r8());} //0x3C
void CPU::cpu_DEC_A() {DEC8(dest_r8());} //0x3D
void CPU::cpu_LD_A_n() {set_r8(dest_r8(), fetch8());} //0x3E
void CPU::cpu_CCF() {
  setFlagz(flag_z(), false, false, !flag_c());
} // 0x3F
void CPU::cpu_LD_B_B() {
  set_r8(dest_r8(), src_r8());
  if (gb.on_breakpoint)
    gb.on_breakpoint(gb);
} //0x40
void CPU::cpu_LD_B_C() {set_r8(dest_r8(), src_r8());} //0x41
void CPU::cpu_LD_B_D() {set_r8(dest_r8(), src_r8());} //0x42
void CPU::cpu_LD_B_E() {set_r8(dest_r8(), src_r8());} //0x43
void CPU::cpu_LD_B_H() {set_r8(dest_r8(), src_r8());} //0x44
void CPU::cpu_LD_B_L() {set_r8(dest_r8(), src_r8());} //0x45
void CPU::cpu_LD_B_HL() {set_r8(dest_r8(), src_r8());} //0x46
void CPU::cpu_LD_B_A() {set_r8(dest_r8(), src_r8());} //0x47
void CPU::cpu_LD_C_B() {set_r8(dest_r8(), src_r8());} //0x48
void CPU::cpu_LD_C_C() {set_r8(dest_r8(), src_r8());} //0x49
void CPU::cpu_LD_C_D() {set_r8(dest_r8(), src_r8());} //0x4A
void CPU::cpu_LD_C_E() {set_r8(dest_r8(), src_r8());} //0x4B
void CPU::cpu_LD_C_H() {set_r8(dest_r8(), src_r8());} //0x4C
void CPU::cpu_LD_C_L() {set_r8(dest_r8(), src_r8());} //0x4D
void CPU::cpu_LD_C_HL() {set_r8(dest_r8(), src_r8());} //0x4E
void CPU::cpu_LD_C_A() {set_r8(dest_r8(), src_r8());} //0x4F
void CPU::cpu_LD_D_B() {set_r8(dest_r8(), src_r8());} //0x50
void CPU::cpu_LD_D_C() {set_r8(dest_r8(), src_r8());} //0x51
void CPU::cpu_LD_D_D() {set_r8(dest_r8(), src_r8());} //0x52
void CPU::cpu_LD_D_E() {set_r8(dest_r8(), src_r8());} //0x53
void CPU::cpu_LD_D_H() {set_r8(dest_r8(), src_r8());} //0x54
void CPU::cpu_LD_D_L() {set_r8(dest_r8(), src_r8());} //0x55
void CPU::cpu_LD_D_HL() {set_r8(dest_r8(), src_r8());} //0x56
void CPU::cpu_LD_D_A() {set_r8(dest_r8(), src_r8());} //0x57
void CPU::cpu_LD_E_B() {set_r8(dest_r8(), src_r8());} //0x58
void CPU::cpu_LD_E_C() {set_r8(dest_r8(), src_r8());} //0x59
void CPU::cpu_LD_E_D() {set_r8(dest_r8(), src_r8());} //0x5A
void CPU::cpu_LD_E_E() {set_r8(dest_r8(), src_r8());} //0x5B
void CPU::cpu_LD_E_H() {set_r8(dest_r8(), src_r8());} //0x5C
void CPU::cpu_LD_E_L() {set_r8(dest_r8(), src_r8());} //0x5D
void CPU::cpu_LD_E_HL() {set_r8(dest_r8(), src_r8());} //0x5E
void CPU::cpu_LD_E_A() {set_r8(dest_r8(), src_r8());} //0x5F
void CPU::cpu_LD_H_B() {set_r8(dest_r8(), src_r8());} //0x60
void CPU::cpu_LD_H_C() {set_r8(dest_r8(), src_r8());} //0x61
void CPU::cpu_LD_H_D() {set_r8(dest_r8(), src_r8());} //0x62
void CPU::cpu_LD_H_E() {set_r8(dest_r8(), src_r8());} //0x63
void CPU::cpu_LD_H_H() {set_r8(dest_r8(), src_r8());} //0x64
void CPU::cpu_LD_H_L() {set_r8(dest_r8(), src_r8());} //0x65
void CPU::cpu_LD_H_HL() {set_r8(dest_r8(), src_r8());} //0x66
void CPU::cpu_LD_H_A() {set_r8(dest_r8(), src_r8());} //0x67
void CPU::cpu_LD_L_B() {set_r8(dest_r8(), src_r8());} //0x68
void CPU::cpu_LD_L_C() {set_r8(dest_r8(), src_r8());} //0x69
void CPU::cpu_LD_L_D() {set_r8(dest_r8(), src_r8());} //0x6A
void CPU::cpu_LD_L_E() {set_r8(dest_r8(), src_r8());} //0x6B
void CPU::cpu_LD_L_H() {set_r8(dest_r8(), src_r8());} //0x6C
void CPU::cpu_LD_L_L() {set_r8(dest_r8(), src_r8());} //0x6D
void CPU::cpu_LD_L_HL() {set_r8(dest_r8(), src_r8());} //0x6E
void CPU::cpu_LD_L_A() {set_r8(dest_r8(), src_r8());} //0x6F
void CPU::cpu_LD_HL_B() {set_r8(dest_r8(), src_r8());} //0x70
void CPU::cpu_LD_HL_C() {set_r8(dest_r8(), src_r8());} //0x71
void CPU::cpu_LD_HL_D() {set_r8(dest_r8(), src_r8());} //0x72
void CPU::cpu_LD_HL_E() {set_r8(dest_r8(), src_r8());} //0x73
void CPU::cpu_LD_HL_H() {set_r8(dest_r8(), src_r8());} //0x74
void CPU::cpu_LD_HL_L() {set_r8(dest_r8(), src_r8());} //0x75
void CPU::cpu_HALT() {
  cpu_sync();
  pendingClocks = 0;
  const bool enabled = ime || ime_delay == 1;
  if (pendingInterrupts()) {
    if (enabled)
      registers.PC--;
    else
      HaltBug = true;
  } else {
    halted = true;
    gb.bus.hdma_halt();
  }
  justHalted = true;
} //0x76
void CPU::cpu_LD_HL_A() {set_r8(dest_r8(), src_r8());} //0x77
void CPU::cpu_LD_A_B() {set_r8(dest_r8(), src_r8());} //0x78
void CPU::cpu_LD_A_C() {set_r8(dest_r8(), src_r8());} //0x79
void CPU::cpu_LD_A_D() {set_r8(dest_r8(), src_r8());} //0x7A
void CPU::cpu_LD_A_E() {set_r8(dest_r8(), src_r8());} //0x7B
void CPU::cpu_LD_A_H() {set_r8(dest_r8(), src_r8());} //0x7C
void CPU::cpu_LD_A_L() {set_r8(dest_r8(), src_r8());} //0x7D
void CPU::cpu_LD_A_HL() {set_r8(dest_r8(), src_r8());} //0x7E
void CPU::cpu_LD_A_A() {set_r8(dest_r8(), src_r8());} //0x7F
void CPU::cpu_ADD_A_B() {ALU_ADD(src_r8());} //0x80
void CPU::cpu_ADD_A_C() {ALU_ADD(src_r8());} //0x81
void CPU::cpu_ADD_A_D() {ALU_ADD(src_r8());} //0x82
void CPU::cpu_ADD_A_E() {ALU_ADD(src_r8());} //0x83
void CPU::cpu_ADD_A_H() {ALU_ADD(src_r8());} //0x84
void CPU::cpu_ADD_A_L() {ALU_ADD(src_r8());} //0x85
void CPU::cpu_ADD_A_HL() {ALU_ADD(src_r8());} //0x86
void CPU::cpu_ADD_A_A() {ALU_ADD(src_r8());} //0x87
void CPU::cpu_ADC_A_B() {ALU_ADD(src_r8(), true);} //0x88
void CPU::cpu_ADC_A_C() {ALU_ADD(src_r8(), true);} //0x89
void CPU::cpu_ADC_A_D() {ALU_ADD(src_r8(), true);} //0x8A
void CPU::cpu_ADC_A_E() {ALU_ADD(src_r8(), true);} //0x8B
void CPU::cpu_ADC_A_H() {ALU_ADD(src_r8(), true);} //0x8C
void CPU::cpu_ADC_A_L() {ALU_ADD(src_r8(), true);} //0x8D
void CPU::cpu_ADC_A_HL() {ALU_ADD(src_r8(), true);} //0x8E
void CPU::cpu_ADC_A_A() {ALU_ADD(src_r8(), true);} //0x8F
void CPU::cpu_SUB_A_B() {ALU_SUB(src_r8());} //0x90
void CPU::cpu_SUB_A_C() {ALU_SUB(src_r8());} //0x91
void CPU::cpu_SUB_A_D() {ALU_SUB(src_r8());} //0x92
void CPU::cpu_SUB_A_E() {ALU_SUB(src_r8());} //0x93
void CPU::cpu_SUB_A_H() {ALU_SUB(src_r8());} //0x94
void CPU::cpu_SUB_A_L() {ALU_SUB(src_r8());} //0x95
void CPU::cpu_SUB_A_HL() {ALU_SUB(src_r8());} //0x96
void CPU::cpu_SUB_A_A() {ALU_SUB(src_r8());} //0x97
void CPU::cpu_SBC_A_B() {ALU_SUB(src_r8(), true);} //0x98
void CPU::cpu_SBC_A_C() {ALU_SUB(src_r8(), true);} //0x99
void CPU::cpu_SBC_A_D() {ALU_SUB(src_r8(), true);} //0x9A
void CPU::cpu_SBC_A_E() {ALU_SUB(src_r8(), true);} //0x9B
void CPU::cpu_SBC_A_H() {ALU_SUB(src_r8(), true);} //0x9C
void CPU::cpu_SBC_A_L() {ALU_SUB(src_r8(), true);} //0x9D
void CPU::cpu_SBC_A_HL() {ALU_SUB(src_r8(), true);} //0x9E
void CPU::cpu_SBC_A_A() {ALU_SUB(src_r8(), true);} //0x9F
void CPU::cpu_AND_A_B() {ALU_AND(src_r8());} //0xA0
void CPU::cpu_AND_A_C() {ALU_AND(src_r8());} //0xA1
void CPU::cpu_AND_A_D() {ALU_AND(src_r8());} //0xA2
void CPU::cpu_AND_A_E() {ALU_AND(src_r8());} //0xA3
void CPU::cpu_AND_A_H() {ALU_AND(src_r8());} //0xA4
void CPU::cpu_AND_A_L() {ALU_AND(src_r8());} //0xA5
void CPU::cpu_AND_A_HL() {ALU_AND(src_r8());} //0xA6
void CPU::cpu_AND_A_A() {ALU_AND(src_r8());} //0xA7
void CPU::cpu_XOR_A_B() {ALU_XOR(src_r8());} //0xA8
void CPU::cpu_XOR_A_C() {ALU_XOR(src_r8());} //0xA9
void CPU::cpu_XOR_A_D() {ALU_XOR(src_r8());} //0xAA
void CPU::cpu_XOR_A_E() {ALU_XOR(src_r8());} //0xAB
void CPU::cpu_XOR_A_H() {ALU_XOR(src_r8());} //0xAC
void CPU::cpu_XOR_A_L() {ALU_XOR(src_r8());} //0xAD
void CPU::cpu_XOR_A_HL() {ALU_XOR(src_r8());} //0xAE
void CPU::cpu_XOR_A_A() {ALU_XOR(src_r8());} //0xAF
void CPU::cpu_OR_A_B() {ALU_OR(src_r8());} //0xB0
void CPU::cpu_OR_A_C() {ALU_OR(src_r8());} //0xB1
void CPU::cpu_OR_A_D() {ALU_OR(src_r8());} //0xB2
void CPU::cpu_OR_A_E() {ALU_OR(src_r8());} //0xB3
void CPU::cpu_OR_A_H() {ALU_OR(src_r8());} //0xB4
void CPU::cpu_OR_A_L() {ALU_OR(src_r8());} //0xB5
void CPU::cpu_OR_A_HL() {ALU_OR(src_r8());} //0xB6
void CPU::cpu_OR_A_A() {ALU_OR(src_r8());} //0xB7
void CPU::cpu_CP_A_B() {ALU_SUB(src_r8(), false, false);} //0xB8
void CPU::cpu_CP_A_C() {ALU_SUB(src_r8(), false, false);} //0xB9
void CPU::cpu_CP_A_D() {ALU_SUB(src_r8(), false, false);} //0xBA
void CPU::cpu_CP_A_E() {ALU_SUB(src_r8(), false, false);} //0xBB
void CPU::cpu_CP_A_H() {ALU_SUB(src_r8(), false, false);} //0xBC
void CPU::cpu_CP_A_L() {ALU_SUB(src_r8(), false, false);} //0xBD
void CPU::cpu_CP_A_HL() {ALU_SUB(src_r8(), false, false);} //0xBE
void CPU::cpu_CP_A_A() {ALU_SUB(src_r8(), false, false);} //0xBF
void CPU::cpu_RET_NZ() {RET_CC(cond());} //0xC0
void CPU::cpu_POP_BC() {registers.BC = pop16();} //0xC1
void CPU::cpu_JP_NZ_nn() {JP(cond());} //0xC2
void CPU::cpu_JP_nn() {JP(true);} //0xC3
void CPU::cpu_CALL_NZ_nn() {CALL(cond());} //0xC4
void CPU::cpu_PUSH_BC() {PUSH(registers.BC);} //0xC5
void CPU::cpu_ADD_A_n() {ALU_ADD(fetch8());} //0xC6
void CPU::cpu_RST_00() {RST(0x00);} //0xC7
void CPU::cpu_RET_Z() {RET_CC(cond());} //0xC8
void CPU::cpu_RET() {
  registers.PC = pop16();
  cpu_idle();
} //0xC9
void CPU::cpu_JP_Z_nn() {
  JP(cond());
} // 0xCA
void CPU::cpu_CB_Prefix() {//0xCB
  cb_opcode = fetch8();
  (this->*CB_Prefix[cb_opcode].exe)();
}
void CPU::cpu_CALL_Z_nn() {CALL(cond());} //0xCC
void CPU::cpu_CALL_nn() {CALL(true);} //0xCD
void CPU::cpu_ADC_A_n() {ALU_ADD(fetch8(), true);} //0xCE
void CPU::cpu_RST_08() {RST(0x08);} //0xCF
void CPU::cpu_RET_NC() {RET_CC(cond());} //0xD0
void CPU::cpu_POP_DE() {registers.DE = pop16();} //0xD1
void CPU::cpu_JP_NC_nn() {JP(cond());} //0xD2
void CPU::cpu_CALL_NC_nn() {CALL(cond());} //0xD4
void CPU::cpu_PUSH_DE() {PUSH(registers.DE);} //0xD5
void CPU::cpu_SUB_A_n() {ALU_SUB(fetch8());} //0xD6
void CPU::cpu_RST_10() {RST(0x10);} //0xD7
void CPU::cpu_RET_C() {RET_CC(cond());} //0xD8
void CPU::cpu_RETI() {
  registers.PC = pop16();
  cpu_idle();
  ime = true;
} //0xD9
void CPU::cpu_JP_C_nn() {JP(cond());} //0xDA
void CPU::cpu_CALL_C_nn() {CALL(cond());} //0xDC
void CPU::cpu_SBC_A_n() {ALU_SUB(fetch8(), true);} //0xDE
void CPU::cpu_RST_18() {RST(0x18);} //0xDF
void CPU::cpu_LDH_n_A() {
  mem_write(
	    0xFF00 + fetch8(),
	    registers.A
	    );
} //0xE0
void CPU::cpu_POP_HL() {registers.HL = pop16();} //0xE1
void CPU::cpu_LDH_C_A() {
  mem_write(
	    0xFF00 + registers.C,
	    registers.A
	    );
} //0xE2
void CPU::cpu_PUSH_HL() {PUSH(registers.HL);} //0xE5
void CPU::cpu_AND_A_n() {ALU_AND(fetch8());} //0xE6
void CPU::cpu_RST_20() {RST(0x20);} //0xE7
void CPU::cpu_ADD_SP_n() {
  registers.SP = SP_plus_e8();
  cpu_idle();
  cpu_idle();
} //0xE8
void CPU::cpu_JP_HL() {registers.PC = registers.HL;} //0xE9
void CPU::cpu_LD_nn_A() {
  mem_write(fetch16(), registers.A);
} //0xEA
void CPU::cpu_XOR_A_n() {ALU_XOR(fetch8());} //0xEE
void CPU::cpu_RST_28() {RST(0x28);} //0xEF
void CPU::cpu_LDH_A_n() {
  registers.A = mem_read(0xFF00 + fetch8());
} //0xF0
void CPU::cpu_POP_AF() {registers.AF = pop16() & 0xFFF0;} //0xF1
void CPU::cpu_LDH_A_C() {registers.A = mem_read(0xFF00 + registers.C);} //0xF2
void CPU::cpu_DI() {
  ime = false;
  ime_delay = 0;
} //0xF3
void CPU::cpu_PUSH_AF() {PUSH(registers.AF);} //0xF5
void CPU::cpu_OR_A_n() {ALU_OR(fetch8());} //0xF6
void CPU::cpu_RST_30() {RST(0x30);} //0xF7
void CPU::cpu_LD_HL_SP_N() {
  registers.HL = SP_plus_e8();
  cpu_idle();
} //0xF8
void CPU::cpu_LD_SP_HL() {
  registers.SP = registers.HL;
  cpu_idle();
} //0xF9
void CPU::cpu_LD_A_nn() {
  registers.A = mem_read(fetch16());
} //0xFA
void CPU::cpu_EI() {
  if (!ime_delay) ime_delay = 2;
} //0xFB
void CPU::cpu_CP_A_n() {
  ALU_SUB(fetch8(), false, false);
} //0xFE
void CPU::cpu_RST_38() {RST(0x38);} //0xFF   


void CPU::CB_RLC(){
  uint8_t v = get_r8(cb_opcode);
  RLC(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_RRC(){
  uint8_t v = get_r8(cb_opcode);
  RRC(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_RL(){
  uint8_t v = get_r8(cb_opcode);
  RL(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_RR(){
  uint8_t v = get_r8(cb_opcode);
  RR(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_SLA(){
  uint8_t v = get_r8(cb_opcode);
  SLA(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_SRA(){
  uint8_t v = get_r8(cb_opcode);
  SRA(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_SWAP(){
  uint8_t v = get_r8(cb_opcode);
  SWAP(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_SRL(){
  uint8_t v = get_r8(cb_opcode);
  SRL(v);
  set_r8(cb_opcode, v);
}

void CPU::CB_BIT(){
  BIT((cb_opcode >> 3) & 0x07, get_r8(cb_opcode));
}

void CPU::CB_SET(){
  uint8_t v = get_r8(cb_opcode);
  SET((cb_opcode >> 3) & 0x07, v);
  set_r8(cb_opcode, v);
}

void CPU::CB_RES(){
  uint8_t v = get_r8(cb_opcode);
  RES((cb_opcode >> 3) & 0x07, v);
  set_r8(cb_opcode, v);
}


