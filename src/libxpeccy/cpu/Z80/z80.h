#pragma once

#include "../cpu.h"

// flags live in flags[] (flgC..flgS), regF is only a copy filled by z80_get_af()
#define regAF regs[0].w
#define regA regs[0].h
#define regF regs[0].l
#define regBC regs[1].w
#define regBCa regs[1].ih
#define regB regs[1].h
#define regC regs[1].l
#define regDE regs[2].w
#define regDEa regs[2].ih
#define regD regs[2].h
#define regE regs[2].l
#define regHL regs[3].w
#define regHLa regs[3].ih
#define regH regs[3].h
#define regL regs[3].l
#define regIX regs[4].w
#define regIXh regs[4].h
#define regIXl regs[4].l
#define regIY regs[5].w
#define regIYh regs[5].h
#define regIYl regs[5].l
#define regSP regs[6].w		// sp must be 6 for capability/deBUGa
#define regSPh regs[6].h
#define regSPl regs[6].l
#define regPC regs[7].w
#define regPCh regs[7].h
#define regPCl regs[7].l
#define regWZ regs[8].w
#define regWZh regs[8].h
#define regWZl regs[8].l
#define regI regs[9].l
#define regR regs[9].h
#define regR7 regs[9].ih
#define regAFa regs[10].w
#define regAa regs[10].h
#define regFa regs[10].l
#define regIM regs[11].l
#define regIMN regs[12].l	// Z80N: the mode the Next's interrupt controller snooped (ED 46/56/5E, not after DD/FD)

#define flgC	flags[0]
#define flgN	flags[1]
#define flgPV	flags[2]
#define flgF3	flags[3]
#define flgH	flags[4]
#define flgF5	flags[5]
#define flgZ	flags[6]
#define flgS	flags[7]
#define flgIFF1	flags[8]
#define flgIFF2	flags[9]
#define flgResPV flags[10]		// reset PV flag on INT
// The Q register, which only scf and ccf can see: they or the last flag update
// into bits 3 and 5, and "last" means the instruction right before this one.
// flgFW is what the instruction now running has done, latched into flgQ by
// z80_exec when the next one starts.
#define flgFW	flags[11]		// this instruction has written the flags
#define flgQ	flags[12]		// ...and so had the one before it

#include "z80_macro.h"

enum {
	Z80_REG_PC = 1,
	Z80_REG_SP,
	Z80_REG_AF,
	Z80_REG_BC,
	Z80_REG_DE,
	Z80_REG_HL,
	Z80_REG_AFA,
	Z80_REG_BCA,
	Z80_REG_DEA,
	Z80_REG_HLA,
	Z80_REG_IX,
	Z80_REG_IY,
	Z80_REG_A,
	Z80_REG_AA,
	Z80_REG_I,
	Z80_REG_R,
	Z80_REG_WZ,
	Z80_REG_IM,
	Z80_FLG_IFF1,
	Z80_FLG_IFF2,
	Z80_REG_IE,
	Z80_REG_IR
};

#define Z80_INT	1
#define Z80_NMI	(1<<1)

extern const opTabSet z80_tabs;

void z80_init(CPU*);
void z80_reset(CPU*);
int z80_exec(CPU*);
// z80_exec() short of the end-of-instruction signal: *end is 1 when an instruction
// ran and wants xend, which the caller sends with cpu->t one tick back
int z80_exec_open(CPU*, int* end);
int z80_int_ready(CPU*);		// the next exec takes an interrupt (NMI, or INT as z80_int takes it)
// Step Out counts calls, interrupts too, up to a cap past which it gives up
static inline void z80_count_call(CPU* cpu) {
	if (!cpu->flgRetBRK) return;
	if (cpu->regCallCnt < 65000) cpu->regCallCnt++;
	else cpu->flgRetBRK = 0;
}
xAsmScan z80_asm(int, const char*, char*);
xAsmScan z80_asm_tabs(const opTabSet*, int, const char*, char*);
// the Next's Z80N (z80n.c): the Z80 core on tables of its own
void z80n_init(CPU*);
void z80n_reset(CPU*);
xAsmScan z80n_asm(int, const char*, char*);
xMnem z80_mnem(CPU*, int, cbmr, void*);

/*
void z80_get_regs(CPU*, xRegBunch*);
void z80_set_regs(CPU*, xRegBunch);
*/
void z80_set_flag(CPU*, int);
int z80_get_flag(CPU*);

// register pairs the flags/refresh split makes awkward to touch by hand
void z80_set_af(CPU*, int);
int z80_get_af(CPU*);
void z80_set_ir(CPU*, int);
int z80_get_r(CPU*);


// internal

int z80_mrd(CPU*, int);
void z80_mwr(CPU*, int, int);
void z80_wait(CPU*, int, int);		// n internal ticks with an address on the bus
void z80_wait_kept(CPU*, int, int);	// ...with flgFAST too
int z80_iord(CPU*, int);
void z80_iowr(CPU*, int, int);
// alu
unsigned char z80_inc8(CPU*, unsigned char);
unsigned char z80_dec8(CPU*, unsigned char);
unsigned char z80_add8(CPU*, unsigned char, unsigned char);
unsigned char z80_sub8(CPU*, unsigned char, unsigned char);
unsigned short z80_add16(CPU*, unsigned short, unsigned short);
unsigned short z80_adc16(CPU*, unsigned short, unsigned short, unsigned char);
unsigned short z80_sub16(CPU*, unsigned short, unsigned short, unsigned char);
void z80_and8(CPU*, unsigned char);
void z80_or8(CPU*, unsigned char);
void z80_xor8(CPU*, unsigned char);
void z80_cp8(CPU*, unsigned char);
// rotation
unsigned char z80_rl(CPU*, unsigned char);
unsigned char z80_rr(CPU*, unsigned char);
unsigned char z80_rlc(CPU*, unsigned char);
unsigned char z80_rrc(CPU*, unsigned char);
unsigned char z80_sla(CPU*, unsigned char);
unsigned char z80_sra(CPU*, unsigned char);
unsigned char z80_sll(CPU*, unsigned char);
unsigned char z80_srl(CPU*, unsigned char);

unsigned short z80_pop(CPU*);
void z80_push(CPU*, unsigned short);
void z80_ret(CPU*);
