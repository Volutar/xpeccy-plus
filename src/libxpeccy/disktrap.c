// Fast disk access's ROM traps.
//
// With fast disk access the controller is quick already: a step, the wait for an ID,
// a byte under the head take next to no time. What is left of a load is the Z80's
// own: TR-DOS waits ~93 ms before and after a seek to another track (#3DFD), 0.9 s
// for the motor after NOT READY (#3EA0), and takes the bytes in a loop of 58 T each
// (#3FE5); +3DOS times the steps and the head's settling (#201C) and the motor's
// spin-up (#2140) itself, and has a byte loop of its own (#21C3). As the tape's flash
// load does, a trap acts on ROM code it knows by its bytes, at the fetch of one of
// its opcodes:
// - a delay loop is left at its last turn: the counters, the flags, the registers and
//   the stack end as they would, only the time and R differ;
// - a byte loop gets all of the sector's bytes but its last at once, each read from
//   the port and written to memory as the loop's INI/OUTI would, the controller given
//   its turn for the next; the CPU's own INI/OUTI takes the last one, and the loop
//   ends on the controller's status as it always does.
// Only with fast disk access on, and not while an RZX plays or records (it counts the
// fetches). A loader of its own is left as it is - but for TR-DOS's byte loop when it
// calls that (Battle Command); a +3 one keeps its real time (the uPD765's slow).

#include "disktrap.h"
#include "fdc.h"
#include "cpu/Z80/z80.h"

int dtrap_off = 0;

static int dtrap_page(int type, int page) {
	if (type == DIF_BDI) return (page == 0x3e) || (page == 0x3f);
	if (type == DIF_P3DOS) return (page == 0x20) || (page == 0x21);
	return 0;
}

// Called at every frame's end, before its state is kept: the interface or the machine may
// have changed. The pages follow the interface only - the switch is read at the fetch, so
// a state taken or loaded holds the same pages whatever the switch did meanwhile
void dtrap_arm(Computer* comp) {
	static const int pages[] = {0x20, 0x21, 0x3e, 0x3f};
	Memory* mem = comp->mem;
	if (mem->pgshift != 8) return;
	int type = comp->dif->type;
	for (int i = 0; i < 4; i++) {
		int on = dtrap_page(type, pages[i]);
		if (!!(mem->m1trap[pages[i]] & M1T_DISK) != on)
			mem_set_m1trap(mem, pages[i], M1T_DISK, on);
	}
}

// the ROM's code at adr, byte for byte
static int rom_is(Computer* comp, int adr, const unsigned char* code, int len) {
	Memory* mem = comp->mem;
	for (int i = 0; i < len; i++) {
		MemPage* pg = mem_get_page(mem, adr + i);
		if ((pg->type != MEM_ROM) || (mem_page_rd(pg, adr + i) != code[i])) return 0;
	}
	return 1;
}

// TR-DOS #3DFF: LD C,#FF / #3E01 DEC C / JR NZ,#3E01 / DEC A / JR NZ,#3DFF / RET
static const unsigned char tr_delay[] = {0x0e, 0xff, 0x0d, 0x20, 0xfd, 0x3d, 0x20, 0xf8, 0xc9};
// TR-DOS #3FE5: IN A,(#FF) / AND #C0 / JR Z,#3FE5 / RET M / INI / JR #3FE5; #3FCA the same with OUTI
static const unsigned char tr_ini[] = {0xdb, 0xff, 0xe6, 0xc0, 0x28, 0xfa, 0xf8, 0xed, 0xa2, 0x18, 0xf5};
static const unsigned char tr_outi[] = {0xdb, 0xff, 0xe6, 0xc0, 0x28, 0xfa, 0xf8, 0xed, 0xa3, 0x18, 0xf5};
// +3DOS (ROM 2, 4.0 and 4.1) #201C: LD L,#DC / #201E DEC L / JR NZ,#201E / DEC A / JR NZ,#201C / RET:
// A ms
static const unsigned char p3_delay[] = {0x2e, 0xdc, 0x2d, 0x20, 0xfd, 0x3d, 0x20, 0xf8, 0xc9};
// #2140: PUSH AF / LD BC,#3548 / #2144 DEC BC / LD A,B / OR C / JR NZ,#2144 / POP AF / DEC A /
// JR NZ,#2140: A tenths of a second for the motor to spin up
static const unsigned char p3_motor[] = {0xf5, 0x01, 0x48, 0x35, 0x0b, 0x78, 0xb1, 0x20, 0xfb, 0xf1, 0x3d,
	0x20, 0xf3};
// #21C3: LD B,#3F / INI / LD B,#2F / #21C9 IN A,(C) / JP P,#21C9 / AND D / JP NZ,#21C3
static const unsigned char p3_ini[] = {0x06, 0x3f, 0xed, 0xa2, 0x06, 0x2f, 0xed, 0x78, 0xf2, 0xc9, 0x21,
	0xa2, 0xc2, 0xc3, 0x21};

// INI's work for each byte of the sector but its last; port: B as the loop has it
// when INI reads (-1: B counts down with INI, as in TR-DOS)
static void dtrap_ini(Computer* comp, int port) {
	CPU* cpu = comp->cpu;
	DiskIF* dif = comp->dif;
	if (!dif_trap_more(dif, 0)) return;
	cpu->xsync(cpu);		// the ray up to the writes, as z80_mwr has it
	do {
		int v = cpu->ird((port < 0) ? cpu->regBC : ((port << 8) | cpu->regC), cpu->xptr) & 0xff;
		cpu->mwr(cpu->regHL, v, cpu->xptr);
		cpu->regHL++;
		if (port < 0) cpu->regB--;
		dif_trap_turn(dif);
	} while (dif_trap_more(dif, 0));
}

// OUTI's: B counted down before the port is written
static void dtrap_outi(Computer* comp) {
	CPU* cpu = comp->cpu;
	DiskIF* dif = comp->dif;
	while (dif_trap_more(dif, 1)) {
		int v = cpu->mrd(cpu->regHL, 0, cpu->xptr) & 0xff;
		cpu->regB--;
		cpu->iwr(cpu->regBC, v, cpu->xptr);
		cpu->regHL++;
		dif_trap_turn(dif);
	}
}

// +3DOS's spin-up at #2144: this turn of the inner count is its last, and so is this one
// of the outer, kept on the stack by its PUSH AF. The AF its last turn would have pushed:
// A 1 and DEC A's flags from 2 (C kept) - or this one's own, when it is that turn already.
static void dtrap_motor(Computer* comp) {
	CPU* cpu = comp->cpu;
	int sp = cpu->regSP;
	int a = mem_rd_fast(comp->mem, (sp + 1) & 0xffff);
	cpu->regBC = 1;
	if (a == 1) return;
	int f = mem_rd_fast(comp->mem, sp);
	cpu->xsync(cpu);
	cpu->mwr(sp, 0x02 | (f & 0x01), cpu->xptr);
	cpu->mwr((sp + 1) & 0xffff, 1, cpu->xptr);
}

void dtrap_fetch(Computer* comp, int adr) {
	if (dtrap_off || !(fdcFlag & FDC_FAST) || comp->rzx.play || comp->rzx.rec.on) return;
	CPU* cpu = comp->cpu;
	if (comp->dif->type == DIF_BDI) {
		if (!comp->flgDOS) return;
		switch (adr) {
			case 0x3e01:			// delay: its counters at their last turn
				if (!rom_is(comp, 0x3dff, tr_delay, sizeof(tr_delay))) break;
				cpu->regC = 1;
				cpu->regA = 1;
				break;
			case 0x3fec:
				if (rom_is(comp, 0x3fe5, tr_ini, sizeof(tr_ini))) dtrap_ini(comp, -1);
				break;
			case 0x3fd1:
				if (rom_is(comp, 0x3fca, tr_outi, sizeof(tr_outi))) dtrap_outi(comp);
				break;
		}
	} else if (comp->dif->type == DIF_P3DOS) {
		switch (adr) {
			case 0x201e:
				if (!rom_is(comp, 0x201c, p3_delay, sizeof(p3_delay))) break;
				cpu->regL = 1;
				cpu->regA = 1;
				break;
			case 0x2144:
				if (rom_is(comp, 0x2140, p3_motor, sizeof(p3_motor))) dtrap_motor(comp);
				break;
			case 0x21c5:
				if ((cpu->regB == 0x3f) && rom_is(comp, 0x21c3, p3_ini, sizeof(p3_ini))) dtrap_ini(comp, 0x3f);
				break;
		}
	}
}
