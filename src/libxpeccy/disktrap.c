// Fast disk access's ROM traps: TR-DOS's and +3DOS's delays and byte loops, known by their
// ROM bytes, cut short at an opcode fetch; registers, flags, stack and memory end as the
// ROM's run leaves them, only T and R differ - and interrupts the skipped time would have
// taken are not taken (in TR-DOS, IM1 is EI/RET: the two bytes under SP). A byte loop
// leaves the sector's last byte to the CPU's own INI/OUTI. Never with an RZX (it counts
// fetches) or with the Debugger watching.

#include "disktrap.h"
#include "fdc.h"
#include "cpu/Z80/z80.h"

int dtrap_off = 0;

// the trap pages of each interface, a pair
static const struct {int type; int page[2];} dtrap_pages[] = {
	{DIF_BDI, {0x3e, 0x3f}},
	{DIF_P3DOS, {0x20, 0x21}},
};

void dtrap_arm(Computer* comp) {
	int type = (fdcFlag & FDC_FAST) ? comp->dif->type : DIF_NONE;
	for (int i = 0; i < 2; i++)
		for (int k = 0; k < 2; k++)
			mem_set_m1trap(comp->mem, dtrap_pages[i].page[k], M1T_DISK, dtrap_pages[i].type == type);
	static const int boot[] = {DTRAP_PG_BOOT, DTRAP_PG_CMD, DTRAP_PG_END};
	for (int i = 0; i < 3; i++)
		mem_set_m1trap(comp->mem, boot[i], M1T_TRDOS, comp->dif->type == DIF_BDI);
}

int dtrap_rom_is(Computer* comp, int adr, const unsigned char* code, int len) {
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
// +3DOS (ROM 2, 4.0 and 4.1) #201C: LD L,#DC / #201E DEC L / JR NZ,#201E / DEC A / JR NZ,#201C / RET
static const unsigned char p3_delay[] = {0x2e, 0xdc, 0x2d, 0x20, 0xfd, 0x3d, 0x20, 0xf8, 0xc9};
// #2140: PUSH AF / LD BC,#3548 / #2144 DEC BC / LD A,B / OR C / JR NZ,#2144 / POP AF / DEC A / JR NZ,#2140
static const unsigned char p3_motor[] = {0xf5, 0x01, 0x48, 0x35, 0x0b, 0x78, 0xb1, 0x20, 0xfb, 0xf1, 0x3d,
	0x20, 0xf3};
// #21C3: LD B,#3F / INI / LD B,#2F / #21C9 IN A,(C) / JP P,#21C9 / AND D / JP NZ,#21C3
static const unsigned char p3_ini[] = {0x06, 0x3f, 0xed, 0xa2, 0x06, 0x2f, 0xed, 0x78, 0xf2, 0xc9, 0x21,
	0xa2, 0xc2, 0xc3, 0x21};

// INI's work for each byte but the sector's last; decb: B counts down (TR-DOS), else the
// loop loads it again. A byte the controller did not give up ends it
static void dtrap_ini(Computer* comp, int decb) {
	CPU* cpu = comp->cpu;
	DiskIF* dif = comp->dif;
	if (!dif_trap_more(dif, 0)) return;
	cpu->xsync(cpu);		// the ray up to the writes, as z80_mwr has it
	do {
		int v = cpu->ird(cpu->regBC, cpu->xptr) & 0xff;
		cpu->mwr(cpu->regHL, v, cpu->xptr);
		cpu->regHL++;
		if (decb) cpu->regB--;
		if (dif->fdc->drq) break;
		difSync(dif, 2);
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
		if (dif->fdc->drq) break;
		difSync(dif, 2);
	}
}

// #2144: the inner count's last turn; the outer count on the stack (PUSH AF) set to its last
// too: A 1 and DEC A's flags from 2, C kept. Both through the CPU's bus, as POP and PUSH
static void dtrap_motor(Computer* comp) {
	CPU* cpu = comp->cpu;
	int sp = cpu->regSP;
	cpu->regBC = 1;
	if ((cpu->mrd((sp + 1) & 0xffff, 0, cpu->xptr) & 0xff) == 1) return;
	int f = cpu->mrd(sp, 0, cpu->xptr);
	cpu->xsync(cpu);
	cpu->mwr(sp, 0x02 | (f & 0x01), cpu->xptr);
	cpu->mwr((sp + 1) & 0xffff, 1, cpu->xptr);
}

void dtrap_fetch(Computer* comp, int adr) {
	if (dtrap_off || !(fdcFlag & FDC_FAST) || comp->rzx.play || comp->rzx.rec.on) return;
	if (comp->flgDBG || comp->flgBRKIO || comp_mem_watched(comp)) return;
	CPU* cpu = comp->cpu;
	if (comp->dif->type == DIF_BDI) {
		if (!comp->flgDOS) return;
		switch (adr) {
			case 0x3e01:			// delay: its counters at their last turn
				if (!dtrap_rom_is(comp, 0x3dff, tr_delay, sizeof(tr_delay))) break;
				cpu->regC = 1;
				cpu->regA = 1;
				break;
			case 0x3fec:			// the data register's port, or the CPU's own loop
				if ((cpu->regC == 0x7f) && dtrap_rom_is(comp, 0x3fe5, tr_ini, sizeof(tr_ini))) dtrap_ini(comp, 1);
				break;
			case 0x3fd1:
				if ((cpu->regC == 0x7f) && dtrap_rom_is(comp, 0x3fca, tr_outi, sizeof(tr_outi))) dtrap_outi(comp);
				break;
		}
	} else if (comp->dif->type == DIF_P3DOS) {
		switch (adr) {
			case 0x201e:
				if (!dtrap_rom_is(comp, 0x201c, p3_delay, sizeof(p3_delay))) break;
				cpu->regL = 1;
				cpu->regA = 1;
				break;
			case 0x2144:
				if (dtrap_rom_is(comp, 0x2140, p3_motor, sizeof(p3_motor))) dtrap_motor(comp);
				break;
			case 0x21c5:
				if ((cpu->regBC == 0x3ffd) && dtrap_rom_is(comp, 0x21c3, p3_ini, sizeof(p3_ini))) dtrap_ini(comp, 0);
				break;
		}
	}
}
