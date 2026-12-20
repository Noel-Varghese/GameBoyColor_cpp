#pragma once
#include <cstdint>

//flag readers
static inline bool flag_z(){ return (registers.F & FLAG_Z) != 0; }
static inline bool flag_n(){ return (registers.F & FLAG_N) != 0; }
static inline bool flag_h(){ return (registers.F & FLAG_H) != 0; }
static inline bool flag_c(){ return (registers.F & FLAG_C) != 0; }

//inorder to read and write the memory bus

enum { OAM_BUG_WRITE = 0, OAM_BUG_READ = 1, OAM_BUG_READ_IDU = 2 };
static inline bool in_oam_range(uint16_t a) {
  return a >= 0xFE00 && a <= 0xFEFF;
}
static inline void oam_bug_idu(uint16_t before) {
  if (in_oam_range(before))
    MemoryBusOAM_bug(OAM_BUG_WRITE);
}


static uint8_t mem_read(uint16_t address, bool idu = false) {
  if (in_oam_range(address))
    MemoryBusOAM_bug(idu ? OAM_BUG_READ_IDU : OAM_BUG_READ);
  core_advance_cpu_clock(4);//explain how many T-cycles are consumed  
  return MemoryBus_read(address);//reads a byte from the memory
}

static void mem_write(uint16_t address, uint8_t value) {
  if(in_oam_range(address)) MemoryBusOAM_bug(OAM_BUG_WRITE);
  core_advance_cpu_clock(4);
  MemoryBus_write(address, value);//send the data to the memory bus; TO BE CONTINUED ONCE MEMORY_BUS.h/.cpp is done
}

static uint8_t fetch8(){
  return mem_read(registers.PC++);//helps read the next byte of instructions
}

[[maybe_unused]] static uint16_t fetch16(){//reads 16 bit value from the instruction stream
  uint8_t low = fetch8();
  uint8_t high = fetch8();
  return (uint16_t)((high << 8) | low);//reads a 16-bit immediate value as little-endian by fetching lowByte first and then the highByte
}

//the bits of an opcode say which registers to use, so this functions help serve a whole group
static uint8_t get_r8(uint8_t i){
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

static void set_r8(uint8_t i, uint8_t v){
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

static uint8_t src_r8(){ return get_r8(current_opcode); }
/*
┌───────────┬───────────┬───────────────┐
│  Opcode   │   DEST    │      SRC      │
│  8 bits   │  3 bits   │     3 bits    │
└───────────┴───────────┴───────────────┘
 */
static uint8_t dest_r8(){ return (current_opcode >> 3) & 0x07; }

static void ALU_ADD(uint8_t v, bool is_c = false){//used for addition
  uint8_t a = registers.A;
  uint8_t c = (is_c && (registers.F & FLAG_C))?1:0;
  uint16_t sum = (uint16_t)a+v+c;
  registers.A = (uint8_t)sum;
  setFlagz(registers.A == 0, false, ((a & 0x0F) + (v & 0x0F) + c) > 0x0F, sum > 0xFF);
  //Z=result is 0, N=0for aff, H= carry out of bit 3, C=carry out of bit 7
}

//conditions for JUMP, JR, CALL, RETURN: bits 4-3
static bool cond(){
  switch((current_opcode >> 3) & 0x03){
  case 0: return !flag_z();
  case 1: return flag_z();
  case 2: return !flag_c();
  default: return flag_c();
  }
}

//8-bit ALU

static void ALU_SUB(uint8_t v, bool is_c = 0, bool store = true){//used for subtraction
  uint8_t a = registers.A;
  uint8_t c = (is_c && (registers.F & FLAG_C))?1:0;
  int res = (int)a-v-c;
  if(store) registers.A = (uint8_t)res;
  setFlagz(
	   (uint8_t)res == 0,
	   true,
	   (a & 0x0F) < ((v & 0x0F) + c), res < 0);
}

static void ALU_AND(uint8_t v){
  registers.A &= v;
  setFlagz(registers.A == 0, false, true, false);
}

static void ALU_XOR(uint8_t v){
  registers.A ^= v;
  setFlagz(registers.A == 0, false, false, false);
}

static void ALU_OR(uint8_t v){
  registers.A |= v;
  setFlagz(registers.A == 0, false, false, false);
}

static void INC8(uint8_t i){
  uint8_t v = get_r8(i);
  uint8_t r = (uint8_t)(v + 1);
  set_r8(i, r);
  setFlagz(r == 0, false, (v & 0x0F) == 0x0F, flag_c());
}

static void DEC8(uint8_t i){
  uint8_t v = get_r8(i);
  uint8_t r = (uint8_t)(v - 1);
  set_r8(i, r);
  setFlagz(r == 0, true, (v & 0x0F) == 0x00, flag_c());
}

//for the 16-bit adds

static void ALU_ADD_HL(uint16_t v){
  uint32_t sum = (uint32_t)registers.HL + v;
  setFlagz(
    (registers.F & FLAG_Z) != 0,
    false,
    ((registers.HL & 0x0FFF)+(v & 0x0FFF)) > 0x0FFF,
    sum > 0xFFFF
  );  
  registers.HL = (uint16_t)sum;
  core_advance_cpu_clock(4);
}

//Take the current SP and add it to the immediate 8-bit value to it

static uint16_t SP_plus_e8(){
  uint8_t raw = fetch8();
  uint16_t sp = registers.SP;//just stores the current SP locally
  setFlagz(false, false, ((sp & 0x0F) + (raw & 0x0F)) > 0x0F, ((sp & 0xFF) + raw) > 0xFF);
  return (uint16_t)(sp + (int8_t)raw);
}

//Rotates of A (RLCA, RRCA, RLA, RRA)
//Z is always 0 here

static void ROTATE_RLCA(){//Rotate A Left
  uint8_t a = registers.A, c = a >> 7;//extracts the seventh bit
  registers.A = (uint8_t)((a << 1) | c);//moves everything to the left
  setFlagz(false, false, false, c);
}

static void ROTATE_RRCA(){//opposite of RLCA
  uint8_t a = registers.A, c = a & 1;
  registers.A = (uint8_t)((a >> 1) | (c << 7));//moves everything right
  setFlagz(false, false, false, c);
}

static void ROTATE_RLA(){//Rotate Left A through carry; bit 7 becomes Carry, old carry enters bit 0
  uint8_t a = registers.A, old = flag_c() ? 1:0;
  registers.A = (uint8_t)((a << 1)|old);
  setFlagz(false, false, false, (a >> 7) != 0);
}

static void ROTATE_RRA(){//Rotate Right A through Carry; bit 0 becomes carry, old carry enters bit 7
  uint8_t a = registers.A, old = flag_c()?1:0;
  registers.A = (uint8_t)((a >> 1) | (old << 7));
  setFlagz(false, false, false, (a & 1) != 0);
}

//Decimal Adjust Accumulator
static void ALU_DAA(){//corrects A into the proper decimal/BCD representation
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

static void push16(uint16_t v){
  mem_write(--registers.SP, v >> 8);
  mem_write(--registers.SP, v & 0xFF);
}

static uint16_t pop16(){
  uint8_t low = mem_read(registers.SP++, true);
  uint8_t high = mem_read(registers.SP++);
  return (uint16_t)((high << 8) | low);
}

static void PUSH(uint16_t v) {
  oam_bug_idu(registers.SP);
  core_advance_cpu_clock(4);
  push16(v);
}//consumes the cycles or inotherwords adds into the cycles

/*
JUMP operand is always read, even if JP is not taken so tht the PC points on the next instruction either ways
 */

static void JR(bool take){
  int8_t offset = (int8_t)fetch8();
  if(take){
    registers.PC = (uint16_t)(registers.PC + offset);
    core_advance_cpu_clock(4);
  }
}

static void JP(bool take){
  uint16_t address = fetch16();
  if(take){
    registers.PC = address;
    core_advance_cpu_clock(4);
  }
}

static void CALL(bool take){
  uint16_t address = fetch16();
  if (take) {
    oam_bug_idu(registers.SP);
    core_advance_cpu_clock(4);
    push16(registers.PC);
    registers.PC = address;
  }
}

static void RET_CC(bool take){
  core_advance_cpu_clock(4);
  if(take){
    registers.PC = pop16();
    core_advance_cpu_clock(4);
  }
}

static void RST(uint8_t target) {
  oam_bug_idu(registers.SP);
  core_advance_cpu_clock(4);
  push16(registers.PC);
  registers.PC = target;
}

//CB_Prefix
static void RLC(uint8_t& r){//rotate left circular
  uint8_t c = r >> 7;
  r = (uint8_t)((r << 1) | c);
  setFlagz(r == 0, false, false, c);
}

static void RRC(uint8_t& r){//rotate right circular
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (c << 7));
  setFlagz(r == 0, false, false, c);
}

static void RL(uint8_t& r){//rotate left
  uint8_t c = r >> 7;
  r = (uint8_t)((r << 1) | (flag_c() ? 1:0));
  setFlagz(r == 0, false, false, c);
}

static void RR(uint8_t& r){//rotate right
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (flag_c() ? 0x80 : 0));
  setFlagz(r == 0, false, false, c);
}

static void SLA(uint8_t& r){//Shift Left Arithmatic
  uint8_t c = r >> 7;
  r = (uint8_t)(r << 1);
  setFlagz(r == 0, false, false, c);
}

static void SRA(uint8_t& r){//Shift right arithmatic
  uint8_t c = r & 1;
  r = (uint8_t)((r >> 1) | (r & 0x80));
  setFlagz(r == 0, false, false, c);
}

static void SWAP(uint8_t& r){//exchanges the upper 4 bits(higher nibble) with the lower 4 bit(low nibble)
  r = (uint8_t)((r << 4) | (r >> 4));
  setFlagz(r == 0, false, false, false);
}

static void SRL(uint8_t& r){//Shift Right Logical
  uint8_t c = r & 1;
  r = (uint8_t)(r >> 1);
  setFlagz(r == 0, false, false, c);
}

static void BIT(uint8_t bit, uint8_t r){//Tests a specific bit in a registry or memory location without modifying it
  setFlagz((r & (1 << bit)) == 0, false, true, flag_c());
}

static void RES(uint8_t bit, uint8_t& r){//resets a bit or a specific memory location
  r = (uint8_t)(r & ~(1 << bit));
}

static void SET(uint8_t bit, uint8_t& r){//sets a bit or a specific memory location
  r = (uint8_t)(r | (1 << bit));
}


