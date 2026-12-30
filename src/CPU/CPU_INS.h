#pragma once
#include <cstdint>

//flag readers
bool CPU::flag_z(){ return (registers.F & FLAG_Z) != 0; }
bool CPU::flag_n(){ return (registers.F & FLAG_N) != 0; }
bool CPU::flag_h(){ return (registers.F & FLAG_H) != 0; }
bool CPU::flag_c(){ return (registers.F & FLAG_C) != 0; }

//inorder to read and write the memory bus

enum { OAM_BUG_WRITE = 0, OAM_BUG_READ = 1, OAM_BUG_READ_IDU = 2 };
static inline bool in_oam_range(uint16_t a) {
  return a >= 0xFE00 && a <= 0xFEFF;
}
void CPU::oam_bug_idu(uint16_t before) {
  if (in_oam_range(before)) {
    cpu_sync();
    gb.bus.oam_bug(OAM_BUG_WRITE);
  }
}


void CPU::cpu_run(int clocks) {
  if (clocks > 0)
    gb.advance((uint8_t)clocks);
}
void CPU::cpu_sync() {
  cpu_run(pendingClocks);
  pendingClocks = 0;
}
void CPU::cpu_idle() { pendingClocks += 4; }

uint8_t CPU::mem_read(uint16_t address, bool idu) {
  cpu_sync();
  if (in_oam_range(address))
    gb.bus.oam_bug(idu ? OAM_BUG_READ_IDU : OAM_BUG_READ);
  const uint8_t value = gb.bus.read(address);//reads a byte from the memory
  pendingClocks = 4;//explain how many T-cycles are consumed
  return value;
}


CPU::Conflict CPU::conflictFor(uint16_t address) {
  const ModelProfile &m = gb.model();
  if (m.CGB_Hardware) {
    const bool fast = gb.bus.double_speed();
    switch (address) {
    case 0xFF40: return fast ? Conflict::LcdcCgbDouble : Conflict::LcdcCgb;
    case 0xFF0F: return Conflict::CpuWins;
    case 0xFF45: return fast ? Conflict::ReadOld : Conflict::CpuWins;
    case 0xFF41: return fast ? Conflict::StatCgbDouble : Conflict::StatCgb;
    case 0xFF43: return fast ? Conflict::ScxDmg : Conflict::ReadOld;
    case 0xFF47: case 0xFF48: case 0xFF49:
      return fast ? Conflict::ReadOld : Conflict::PaletteCgb;
    case 0xFF4B: return fast ? Conflict::ReadOld : Conflict::CpuWins;
    default: return Conflict::ReadOld;
    }
  }
  switch (address) {
  case 0xFF0F: return Conflict::CpuWins;
  case 0xFF40: return m.SuperGameBoy ? Conflict::LcdcSgb : Conflict::LcdcDmg;
  case 0xFF41: return Conflict::StatDmg;
  case 0xFF42: return Conflict::ReadNew;
  case 0xFF43: return Conflict::ScxDmg;
  case 0xFF47: case 0xFF48: case 0xFF49:
    return m.SuperGameBoy ? Conflict::ReadNew : Conflict::PaletteDmg;
  case 0xFF4B: return Conflict::WxDmg;
  default: return Conflict::ReadOld;
  }
}

void CPU::mem_write(uint16_t address, uint8_t value) {
  const Conflict conflict =
      ((address & 0xFF80) == 0xFF00) ? conflictFor(address) : Conflict::ReadOld;
  switch (conflict) {
  case Conflict::ReadOld:
    cpu_sync();
    if (in_oam_range(address))
      gb.bus.oam_bug(OAM_BUG_WRITE);
    gb.bus.write(address, value);
    pendingClocks = 4;
    break;
  case Conflict::ReadNew:
    cpu_run(pendingClocks - 1);
    gb.bus.write(address, value);
    pendingClocks = 5;
    break;
  case Conflict::CpuWins:
    cpu_run(pendingClocks + 1);
    gb.bus.write(address, value);
    pendingClocks = 3;
    break;
  case Conflict::StatDmg:
    cpu_run(pendingClocks);
    if (gb.ppu.atLineStartEdge() && (gb.bus.read(address) & 0x28) == 0x08)
      gb.bus.write(address, (uint8_t)~0x20);
    else
      gb.bus.write(address, 0xFF);
    cpu_run(1);
    gb.bus.write(address, value);
    pendingClocks = 3;
    break;
  case Conflict::StatCgb: {
    const uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks);
    gb.bus.write(address, (uint8_t)((old & 0x40) | (value & ~0x40)));
    cpu_run(1);
    gb.bus.write(address, value);
    pendingClocks = 3;
    break;
  }
  case Conflict::StatCgbDouble: {
    const uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks);
    gb.bus.write(address, (uint8_t)((value & ~8) | (old & 8)));
    cpu_run(1);
    gb.bus.write(address, value);
    pendingClocks = 3;
    break;
  }
  case Conflict::PaletteDmg: {
    cpu_run(pendingClocks - 2);
    const uint8_t old = gb.bus.read(address);
    gb.bus.write(address, (uint8_t)(value | old));
    cpu_run(1);
    gb.bus.write(address, value);
    pendingClocks = 5;
    break;
  }
  case Conflict::PaletteCgb: {
    const int late = gb.model().id >= HwModel::CGBD ? 2 : 1;
    cpu_run(pendingClocks - late);
    gb.bus.write(address, value);
    pendingClocks = 4 + late;
    break;
  }
  case Conflict::LcdcDmg: {
    uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks - 2);
    PPU &ppu = gb.ppu;
    if (!(value & 0x02) &&
        ((gb.model().id != HwModel::MGB && ppu.atFirstColumn()) || ppu.fetchingObject()))
      old &= (uint8_t)~0x02;
    gb.bus.write(address, (uint8_t)(old | (value & 0x01)));
    cpu_run(1);
    gb.bus.write(address, value);
    if ((old & 0x20) && !(value & 0x20) && ppu.fetchingWindow())
      ppu.disableWindowGlitch();
    pendingClocks = 5;
    break;
  }
  case Conflict::LcdcSgb: {
    const uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks - 2);
    gb.bus.write(address, value);
    gb.bus.write(address, old);
    cpu_run(1);
    gb.bus.write(address, value);
    pendingClocks = 5;
    break;
  }
  case Conflict::WxDmg:
    cpu_run(pendingClocks);
    gb.bus.write(address, value);
    gb.ppu.setWxJustChanged(true);
    cpu_run(1);
    gb.ppu.setWxJustChanged(false);
    pendingClocks = 3;
    break;
  case Conflict::LcdcCgb: {
    const uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks);
    gb.bus.write(address, value);
    if (old & ~value & 0x10) {
      gb.ppu.setTileSelGlitch(true);
      cpu_run(1);
      gb.ppu.setTileSelGlitch(false);
      pendingClocks = 3;
    } else {
      pendingClocks = 4;
    }
    break;
  }
  case Conflict::LcdcCgbDouble: {
    const uint8_t old = gb.bus.read(address);
    cpu_run(pendingClocks - 2);
    gb.bus.write(address, (uint8_t)((value & ~0x81) | (old & 0x81)));
    gb.ppu.setTileSelGlitch(((value ^ old) & 0x10) != 0);
    cpu_run(2);
    gb.ppu.setTileSelGlitch(false);
    gb.bus.write(address, value);
    pendingClocks = 4;
    break;
  }
  case Conflict::ScxDmg:
    cpu_run(pendingClocks - 2);
    gb.bus.write(address, value);
    pendingClocks = 6;
    break;
  }
}

uint8_t CPU::fetch8(){
  return mem_read(registers.PC++);//helps read the next byte of instructions
}

uint16_t CPU::fetch16(){//reads 16 bit value from the instruction stream
  uint8_t low = fetch8();
  uint8_t high = fetch8();
  return (uint16_t)((high << 8) | low);//reads a 16-bit immediate value as little-endian by fetching lowByte first and then the highByte
}

//the bits of an opcode say which registers to use, so this functions help serve a whole group
uint8_t CPU::get_r8(uint8_t i){
  switch(i & 0x07){
  case 0: return registers.B;
  case 1: return registers.C;
  case 2: return registers.D;
  case 3: return registers.E;
  case 4: return registers.H;
  case 5: return registers.L;
  case 6: return mem_read(registers.HL);
  default: return registers.A;
  }
}

void CPU::set_r8(uint8_t i, uint8_t v){
  switch(i & 0x07){
  case 0: registers.B = v; break;
  case 1: registers.C = v; break;
  case 2: registers.D = v; break;
  case 3: registers.E = v; break;
  case 4: registers.H = v; break;
  case 5: registers.L = v; break;
  case 6: mem_write(registers.HL, v); break;
  default: registers.A = v; break;
  }
}



/*
src_r8 is the traffic police for opcodes 0x80 -> 0xBF
the last 3 bits of the opcode already say which register
   to use, so we only have to read them:

        last 3 bits   register
        000 (0)       B
        001 (1)       C
        010 (2)       D
        011 (3)       E
        100 (4)       H
        101 (5)       L
        110 (6)       [HL]  = the byte in memory at address HL
        111 (7)       A

   "& 0x07" keeps only those last 3 bits.
   Reading [HL] touches memory, so it costs 4 extra cycles.

   So every instruction in the group uses the same one-liner:
        void cpu_ADD_A_B() { ALU_ADD(src_r8()); }
*/

uint8_t CPU::src_r8(){ return get_r8(current_opcode); }
/*
┌───────────┬───────────┬───────────────┐
│  Opcode   │   DEST    │      SRC      │
│  8 bits   │  3 bits   │     3 bits    │
└───────────┴───────────┴───────────────┘
 */
uint8_t CPU::dest_r8(){ return (current_opcode >> 3) & 0x07; }

void CPU::ALU_ADD(uint8_t v, bool is_c){//used for addition
  uint8_t a = registers.A;
  uint8_t c = (is_c && (registers.F & FLAG_C))?1:0;
  uint16_t sum = (uint16_t)a+v+c;
  registers.A = (uint8_t)sum;
  setFlagz(registers.A == 0, false, ((a & 0x0F) + (v & 0x0F) + c) > 0x0F, sum > 0xFF);
  //Z=result is 0, N=0for aff, H= carry out of bit 3, C=carry out of bit 7
}

//conditions for JUMP, JR, CALL, RETURN: bits 4-3
bool CPU::cond(){
  switch((current_opcode >> 3) & 0x03){
  case 0: return !flag_z();
  case 1: return flag_z();
  case 2: return !flag_c();
  default: return flag_c();
  }
}

//8-bit ALU

void CPU::ALU_SUB(uint8_t v, bool is_c, bool store){//used for subtraction
  uint8_t a = registers.A;
  uint8_t c = (is_c && (registers.F & FLAG_C))?1:0;
  int res = (int)a-v-c;
  if(store) registers.A = (uint8_t)res;
  setFlagz(
	   (uint8_t)res == 0,
	   true,
	   (a & 0x0F) < ((v & 0x0F) + c), res < 0);
}

void CPU::ALU_AND(uint8_t v){
  registers.A &= v;
  setFlagz(registers.A == 0, false, true, false);
}

void CPU::ALU_XOR(uint8_t v){
  registers.A ^= v;
  setFlagz(registers.A == 0, false, false, false);
}

void CPU::ALU_OR(uint8_t v){
  registers.A |= v;
  setFlagz(registers.A == 0, false, false, false);
}

void CPU::INC8(uint8_t i){
  uint8_t v = get_r8(i);
  uint8_t r = (uint8_t)(v + 1);
  set_r8(i, r);
  setFlagz(r == 0, false, (v & 0x0F) == 0x0F, flag_c());
}

void CPU::DEC8(uint8_t i){
  uint8_t v = get_r8(i);
  uint8_t r = (uint8_t)(v - 1);
  set_r8(i, r);
  setFlagz(r == 0, true, (v & 0x0F) == 0x00, flag_c());
}

//for the 16-bit adds

void CPU::ALU_ADD_HL(uint16_t v){
  uint32_t sum = (uint32_t)registers.HL + v;
  setFlagz(
    (registers.F & FLAG_Z) != 0,
    false,
    ((registers.HL & 0x0FFF)+(v & 0x0FFF)) > 0x0FFF,
    sum > 0xFFFF
  );  
  registers.HL = (uint16_t)sum;
  cpu_idle();
}

//Take the current SP and add it to the immediate 8-bit value to it

uint16_t CPU::SP_plus_e8(){
  uint8_t raw = fetch8();
  uint16_t sp = registers.SP;//just stores the current SP locally
  setFlagz(false, false, ((sp & 0x0F) + (raw & 0x0F)) > 0x0F, ((sp & 0xFF) + raw) > 0xFF);
  return (uint16_t)(sp + (int8_t)raw);
}

//Rotates of A (RLCA, RRCA, RLA, RRA)
//Z is always 0 here

void CPU::ROTATE_RLCA(){//Rotate A Left
  uint8_t a = registers.A, c = a >> 7;//extracts the seventh bit
  registers.A = (uint8_t)((a << 1) | c);//moves everything to the left
  setFlagz(false, false, false, c);
}

void CPU::ROTATE_RRCA(){//opposite of RLCA
  uint8_t a = registers.A, c = a & 1;
  registers.A = (uint8_t)((a >> 1) | (c << 7));//moves everything right
  setFlagz(false, false, false, c);
}

void CPU::ROTATE_RLA(){//Rotate Left A through carry; bit 7 becomes Carry, old carry enters bit 0
  uint8_t a = registers.A, old = flag_c() ? 1:0;
  registers.A = (uint8_t)((a << 1)|old);
  setFlagz(false, false, false, (a >> 7) != 0);
}

void CPU::ROTATE_RRA(){//Rotate Right A through Carry; bit 0 becomes carry, old carry enters bit 7
  uint8_t a = registers.A, old = flag_c()?1:0;
  registers.A = (uint8_t)((a >> 1) | (old << 7));
  setFlagz(false, false, false, (a & 1) != 0);
}

//Decimal Adjust Accumulator
void CPU::ALU_DAA(){//corrects A into the proper decimal/BCD representation
  uint8_t a = registers.A, adj = 0;
  bool car = flag_c();
  if(!flag_n()){//if addition
    if(flag_h() || (a & 0x0F) > 0x09) adj |= 0x06;
    if(car || a > 0x99){
      adj |= 0x60;
      car = true;
    }
    a += adj;
  }else{
    if(flag_h()) adj |= 0x06;
    if(car) adj |= 0x60;
    a -= adj;
  }
  registers.A = a;
  setFlagz(a == 0, flag_n(), false, car);
}


//stack functions
//important note, the gameboy memory grows downward in memory.Push decrease SP;POP increase SP

void CPU::push16(uint16_t v){
  mem_write(--registers.SP, v >> 8);
  mem_write(--registers.SP, v & 0xFF);
}

uint16_t CPU::pop16(){
  uint8_t low = mem_read(registers.SP++, true);
  uint8_t high = mem_read(registers.SP++);
  return (uint16_t)((high << 8) | low);
}

void CPU::PUSH(uint16_t v) {
  oam_bug_idu(registers.SP);
  cpu_idle();
  push16(v);
}//consumes the cycles or inotherwords adds into the cycles

/*
JUMP operand is always read, even if JP is not taken so tht the PC points on the next instruction either ways
 */

void CPU::JR(bool take){
  int8_t offset = (int8_t)fetch8();
  if(take){
    registers.PC = (uint16_t)(registers.PC + offset);
    cpu_idle();
  }
}

void CPU::JP(bool take){
  uint16_t address = fetch16();
  if(take){
    registers.PC = address;
    cpu_idle();
  }
}

void CPU::CALL(bool take){
  uint16_t address = fetch16();
  if (take) {
    oam_bug_idu(registers.SP);
    cpu_idle();
    push16(registers.PC);
    registers.PC = address;
  }
}

void CPU::RET_CC(bool take){
  cpu_idle();
  if(take){
    registers.PC = pop16();
    cpu_idle();
  }
}

void CPU::RST(uint8_t target) {
  oam_bug_idu(registers.SP);
  cpu_idle();
  push16(registers.PC);
  registers.PC = target;
}

//CB_Prefix
void CPU::RLC(uint8_t& r){//rotate left circular
  uint8_t c = r >> 7;
  r = (uint8_t)((r << 1) | c);
  setFlagz(r == 0, false, false, c);
}

void CPU::RRC(uint8_t& r){//rotate right circular
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (c << 7));
  setFlagz(r == 0, false, false, c);
}

void CPU::RL(uint8_t& r){//rotate left
  uint8_t c = r >> 7;
  r = (uint8_t)((r << 1) | (flag_c() ? 1:0));
  setFlagz(r == 0, false, false, c);
}

void CPU::RR(uint8_t& r){//rotate right
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (flag_c() ? 0x80 : 0));
  setFlagz(r == 0, false, false, c);
}

void CPU::SLA(uint8_t& r){//Shift Left Arithmatic
  uint8_t c = r >> 7;
  r = (uint8_t)(r << 1);
  setFlagz(r == 0, false, false, c);
}

void CPU::SRA(uint8_t& r){//Shift right arithmatic
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (r & 0x80));
  setFlagz(r == 0, false, false, c);
}

void CPU::SWAP(uint8_t& r){//exchanges the upper 4 bits(higher nibble) with the lower 4 bit(low nibble)
  r = (uint8_t)((r << 4) | (r >> 4));
  setFlagz(r == 0, false, false, false);
}

void CPU::SRL(uint8_t& r){//Shift Right Logical
  uint8_t c = r & 1;
  r = (uint8_t)(r >> 1);
  setFlagz(r == 0, false, false, c);
}

void CPU::BIT(uint8_t bit, uint8_t r){//Tests a specific bit in a registry or memory location without modifying it
  setFlagz((r & (1 << bit)) == 0, false, true, flag_c());
}

void CPU::RES(uint8_t bit, uint8_t& r){//resets a bit or a specific memory location
  r = (uint8_t)(r & ~(1 << bit));
}

void CPU::SET(uint8_t bit, uint8_t& r){//sets a bit or a specific memory location
  r = (uint8_t)(r | (1 << bit));
}


