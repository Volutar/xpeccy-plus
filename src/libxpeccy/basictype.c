// BASIC typed letter by letter, as on the 128K, in the 48 BASIC ROM's own editor. The ROM
// is not changed: three opcode fetches in it are watched, on a ROM known by its bytes.
//	#0364	a letter pressed in K mode, about to be made a keyword: stays a letter
//	#18FC	the cursor about to be drawn as K: L, and the ROM goes into L mode itself
//	#1024	ENTER: the words of the line made keywords, before anything reads it
// Only in the editor of a command line, BASIC's or TR-DOS's: not in INPUT, nor in a program.
// Nothing is kept between the fetches, so a state load or a rewind needs no care.
// Never with an RZX: its input was typed the other way.

#include <stdlib.h>
#include <string.h>

#include "basictype.h"
#include "cpu/Z80/z80.h"

#define BT_LETTER	0x0364
#define BT_ENTER	0x1024
#define BT_CURSOR	0x18fc

#define BT_WORDS	0x0095		// the ROM's keywords: a '?', then RND.. COPY; bit 7 ends each
#define BT_WORDS_END	0x0205
#define BT_WORDS_LEN	(BT_WORDS_END - BT_WORDS)

#define TK_RND		0xa5
#define TK_USR		0xc0
#define TK_THEN		0xcb
#define TK_REM		0xea

#define TV_FLAG		0x5c3c
#define ERR_SP		0x5c3d
#define PROG		0x5c53
#define FLAGS2		0x5c6a
#define FLAGX		0x5c71
#define E_LINE		0x5c59
#define K_CUR		0x5c5b
#define WORKSP		0x5c61
#define STKEND		0x5c65
#define VARS		0x5c4b		// the first of the 14 pointers the ROM keeps up, to STKEND

// the code the traps rely on: K_KLC_LET, EDITOR with ED_ERROR's address, ED_ENTER,
// ED_COPY with ED_FULL's address, OUT_CURS
static const unsigned char bt_klc[] = {0x21, 0x29, 0x02, 0xcb, 0x40, 0x28, 0xf4, 0xcb, 0x5a, 0x28, 0x0a, 0xfd,
	0xcb, 0x30, 0x5e, 0xc0, 0x04, 0xc0, 0xc6, 0x20, 0xc9, 0xc6, 0xa5, 0xc9};
static const unsigned char bt_editor[] = {0x2a, 0x3d, 0x5c, 0xe5, 0x21, 0x7f, 0x10, 0xe5, 0xed, 0x73, 0x3d, 0x5c};
static const unsigned char bt_enter[] = {0xe1, 0xe1, 0xe1, 0x22, 0x3d, 0x5c, 0xfd, 0xcb, 0x00, 0x7e, 0xc0, 0xf9, 0xc9};
static const unsigned char bt_copy[] = {0xcd, 0x4d, 0x0d, 0xfd, 0xcb, 0x02, 0x9e, 0xfd, 0xcb, 0x02, 0xae, 0x2a,
	0x8a, 0x5c, 0xe5, 0x2a, 0x3d, 0x5c, 0xe5, 0x21, 0x67, 0x11, 0xe5, 0xed, 0x73, 0x3d, 0x5c};
static const unsigned char bt_curs[] = {0x2a, 0x5b, 0x5c, 0xa7, 0xed, 0x52, 0xc0, 0x3a, 0x41, 0x5c, 0xcb, 0x07,
	0x28, 0x04, 0xc6, 0x43, 0x18, 0x16, 0x21, 0x3b, 0x5c, 0xcb, 0x9e, 0x3e, 0x4b, 0xcb, 0x56, 0x28, 0x0b,
	0xcb, 0xde, 0x3c, 0xfd, 0xcb, 0x30, 0x5e, 0x28, 0x02, 0x3e, 0x43};

static const struct {int adr; const unsigned char* code; int len;} bt_code[] = {
	{0x034f, bt_klc, sizeof(bt_klc)},
	{0x0f2c, bt_editor, sizeof(bt_editor)},
	{0x1024, bt_enter, sizeof(bt_enter)},
	{0x111d, bt_copy, sizeof(bt_copy)},
	{0x18e1, bt_curs, sizeof(bt_curs)},
};

int btype_set(Computer* comp, int on) {
	int was = comp->mem->m1trap[BT_LETTER >> 8] & M1T_BASIC;
	mem_set_m1trap(comp->mem, BT_LETTER >> 8, M1T_BASIC, on);
	mem_set_m1trap(comp->mem, BT_ENTER >> 8, M1T_BASIC, on);
	mem_set_m1trap(comp->mem, BT_CURSOR >> 8, M1T_BASIC, on);
	return !was != !on;
}

static int bt_rd(Computer* comp, int adr) {
	return mem_rd_fast(comp->mem, adr & 0xffff);
}

static int bt_rdw(Computer* comp, int adr) {
	return bt_rd(comp, adr) | (bt_rd(comp, adr + 1) << 8);
}

static void bt_wrw(Computer* comp, int adr, int v) {
	mem_wr_fast(comp->mem, adr, v & 0xff);
	mem_wr_fast(comp->mem, adr + 1, (v >> 8) & 0xff);
}

static int bt_rom(Computer* comp) {
	for (int i = 0; i < (int)(sizeof(bt_code) / sizeof(bt_code[0])); i++) {
		int adr = bt_code[i].adr;
		// each lies in one 16K bank of ROM: a page of it is asked at both ends
		if (mem_get_page(comp->mem, adr)->type != MEM_ROM) return 0;
		if (mem_get_page(comp->mem, adr + bt_code[i].len - 1)->type != MEM_ROM) return 0;
		for (int k = 0; k < bt_code[i].len; k++)
			if (bt_rd(comp, adr + k) != bt_code[i].code[k]) return 0;
	}
	return 1;
}

// A command line edited: the editor's error handler is the one in charge (ED_ERROR), or
// ED_COPY's (ED_FULL) over it while the line is drawn. Over the handler lie the old ERR_SP and
// where the editor returns: BASIC's main loop or TR-DOS (its RST #20), not a program that calls
// it. FLAGX bit 5 is INPUT's
static int bt_editing(Computer* comp) {
	if (bt_rd(comp, FLAGX) & 0x20) return 0;
	int sp = bt_rdw(comp, ERR_SP);
	if (bt_rdw(comp, sp) == 0x1167) sp = bt_rdw(comp, sp + 2);
	if (bt_rdw(comp, sp) != 0x107f) return 0;
	int ret = bt_rdw(comp, sp + 4);
	return (ret == 0x12b4) || (ret == 0x3d2f);
}

static int bt_here(Computer* comp) {
	return !comp->rzx.play && !comp->rzx.rec.on && bt_rom(comp) && bt_editing(comp);
}

// ---- the words

static int bt_up(int c) {return ((c >= 'a') && (c <= 'z')) ? c - 0x20 : c;}
static int bt_letter(int c) {c = bt_up(c); return (c >= 'A') && (c <= 'Z');}

// the ROM's table as it should be: 91 words that end where it does
static int bt_words(Computer* comp, unsigned char* tab) {
	int n = 0;
	for (int i = 0; i < BT_WORDS_LEN; i++) {
		tab[i] = bt_rd(comp, BT_WORDS + i);
		if ((tab[i] & 0x7f) < 0x20) return 0;
		if (tab[i] & 0x80) n++;
	}
	return (n == 0x100 - TK_RND + 1) && (tab[0] & 0x80) && (tab[BT_WORDS_LEN - 1] & 0x80);
}

// The longest keyword s starts with, 0 for none, its length to *len. A space inside one may be
// left out (GOTO); one that ends in a letter ends where the letters do
static int bt_word(const unsigned char* tab, const unsigned char* s, int n, int* len) {
	int best = 0;
	const unsigned char* p = tab + 1;
	*len = 0;
	for (int t = TK_RND; t < 0x100; t++) {
		int i = 0, ok = 1, c;
		do {
			c = *p & 0x7f;
			if (ok && (i < n) && (bt_up(s[i]) == c)) i++;
			else if (c != ' ') ok = 0;
		} while (!(*p++ & 0x80));
		if (!ok || (i <= *len)) continue;
		if (bt_letter(c) && (i < n) && bt_letter(s[i])) continue;
		*len = i;
		best = t;
	}
	return best;
}

// bytes the item at s takes in a line: a number's hidden form, a color or a position with
// its parameters, else one
static int bt_item(const unsigned char* s, int n) {
	int len = (*s == 0x0e) ? 6 : ((*s == 0x16) || (*s == 0x17)) ? 3 : ((*s >= 0x10) && (*s <= 0x15)) ? 2 : 1;
	return (len < n) ? len : n;
}

static int bt_spaces(const unsigned char* s, int n, int i) {
	while ((i < n) && (s[i] == ' ')) i++;
	return i;
}

// USR 15616 and USR 15619: into TR-DOS, which reads its command after REM and a colon
static int bt_usr_dos(const unsigned char* s, int n) {
	int i = bt_spaces(s, n, 0);
	if (i + 5 > n) return 0;
	if (memcmp(s + i, "15616", 5) && memcmp(s + i, "15619", 5)) return 0;
	return (i + 5 == n) || (s[i + 5] < '0') || (s[i + 5] > '9');
}

// the number a typed line begins with, as the ROM's E_LINE_NO reads it; 0: a direct command
static int bt_number(const unsigned char* s, int n) {
	int i = 0, num = 0;
	while ((i < n) && (s[i] <= ' ')) i += bt_item(s + i, n - i);
	for (; (i < n) && (s[i] >= '0') && (s[i] <= '9') && (num < 10000); i++)
		num = num * 10 + s[i] - '0';
	return num;
}

// The program's line of that number: where its text is, its length to *size, 0 for none
static int bt_stored(Computer* comp, int num, int* size) {
	int adr = bt_rdw(comp, PROG), end = bt_rdw(comp, VARS);
	*size = 0;
	while (num && (adr + 4 < end)) {
		int no = (bt_rd(comp, adr) << 8) | bt_rd(comp, adr + 1);
		int len = bt_rdw(comp, adr + 2);
		if (no > num) break;
		if (no == num) {
			*size = (len < end - adr - 4) ? len : end - adr - 4;
			return adr + 4;
		}
		adr += 4 + len;
	}
	return 0;
}

// The word at w stands in the line e in letters: typed there with the keyword keys, it is a
// variable's name (pi, ink), and stays one
static int bt_is_name(const unsigned char* e, int n, const unsigned char* w, int len) {
	int quote = 0, prev = 0, start = 1;
	for (int i = 0, it; i < n; i += it) {
		int c = e[i];
		it = bt_item(e + i, n - i);
		if (it > 1) {
			prev = 0;
			continue;
		}
		if (c == '"') quote = !quote;
		if (!quote) {
			if ((c == TK_REM) || (start && (c == '.'))) break;
			if (!bt_letter(prev) && (i + len <= n) && ((i + len == n) || !bt_letter(e[i + len]))) {
				int k = 0;
				while ((k < len) && (bt_up(e[i + k]) == bt_up(w[k]))) k++;
				if (k == len) return 1;
			}
			start = (c == ':') || (c == TK_THEN) || (start && (c == ' '));
		}
		prev = c;
	}
	return 0;
}

// A line's words made keywords as the 128K's editor makes them: not in strings, not after REM
// (but for TR-DOS's command there) nor in an esxDOS dot command, a space on each side of a word
// taken away. The names of the line e, the one it takes the place of, stay. The new line is
// never longer. *cur: a place in the line, moved with it
static int bt_line(const unsigned char* tab, const unsigned char* s, int n, unsigned char* o, int* cur,
		const unsigned char* e, int elen) {
	int m = 0, quote = 0, dos = 0, prev = 0, at = -1;
	int start = 1;			// where a statement starts: nothing before but the line's number
	int i = 0;
	while (i < n) {
		if ((at < 0) && (i >= *cur)) at = m;
		int len = bt_item(s + i, n - i), t = 0;
		int c = s[i];
		if (len > 1) {
			memcpy(o + m, s + i, len);
			m += len;
			i += len;
			prev = 0;
			continue;
		}
		if (c == '"') quote = !quote;
		if (!quote) {
			if (c >= TK_RND)
				t = c;
			else if ((bt_letter(c) && !bt_letter(prev)) || (c == '<') || (c == '>'))
				t = bt_word(tab, s + i, n - i, &len);
			if (t && (t != c) && bt_letter(c) && bt_is_name(e, elen, s + i, len)) t = 0;
		}
		if (start && (c == '.')) break;
		if (!quote && (c == ':')) start = 1;
		else if ((c != ' ') && ((c < '0') || (c > '9'))) start = 0;
		if (!t) {
			o[m++] = c;
			prev = c;
			i++;
			continue;
		}
		if (t != c) {
			if (m && (o[m - 1] == ' ')) {
				m--;
				if (at > m) at = m;
			}
			i += len;
			if ((i < n) && (s[i] == ' ')) i++;
		} else {
			i++;
		}
		o[m++] = t;
		prev = 0;
		start = (t == TK_THEN);
		if ((t == TK_USR) && bt_usr_dos(s + i, n - i)) dos = 1;
		if (t == TK_REM) {
			int k = bt_spaces(s, n, i);
			if (!dos || (k >= n) || (s[k] != ':')) break;
		}
	}
	// the rest as it is
	if (at < 0) at = m + ((*cur > i) ? *cur - i : 0);
	memcpy(o + m, s + i, n - i);
	m += n - i;
	*cur = (at > m) ? m : at;
	return m;
}

// ---- the traps

// The line at E_LINE swapped for the shorter one, what lies past it and the pointers there
// moved down, as the ROM's RECLAIM_2 moves them
static void bt_enter_line(Computer* comp) {
	unsigned char tab[BT_WORDS_LEN];
	if (!bt_words(comp, tab)) return;
	int beg = bt_rdw(comp, E_LINE);
	int lim = bt_rdw(comp, WORKSP);
	int top = bt_rdw(comp, STKEND);
	if ((beg < 0x5cb6) || (lim <= beg) || (top < lim)) return;
	int max = lim - beg;
	unsigned char* s = malloc(2 * max);
	if (!s) return;
	unsigned char* o = s + max;
	for (int i = 0; i < max; i++) s[i] = bt_rd(comp, beg + i);
	int n = 0;
	while ((n < max) && (s[n] != 0x0d)) n += bt_item(s + n, max - n);
	int elen, eadr = bt_stored(comp, bt_number(s, n), &elen);
	unsigned char* e = malloc(elen + 1);
	if (e && (n < max)) {
		for (int i = 0; i < elen; i++) e[i] = bt_rd(comp, eadr + i);
		int cur = bt_rdw(comp, K_CUR) - beg;
		int inl = (cur >= 0) && (cur <= n);
		int m = bt_line(tab, s, n, o, &cur, e, elen);
		int d = n - m, end = beg + n;
		if (d) {			// any word made a keyword makes the line shorter
			for (int i = 0; i < m; i++) mem_wr_fast(comp->mem, beg + i, o[i]);
			for (int a = end; a < top; a++) mem_wr_fast(comp->mem, a - d, bt_rd(comp, a));
			for (int a = VARS; a <= STKEND; a += 2) {
				int v = bt_rdw(comp, a);
				if (v >= end) bt_wrw(comp, a, v - d);
				else if (v > beg + m) bt_wrw(comp, a, beg + m);
			}
			if (inl) bt_wrw(comp, K_CUR, beg + cur);
		}
	}
	free(e);
	free(s);
}

// The traps went on or off: the line drawn again by the ROM (its own sign for a changed mode),
// so the cursor and the next key are the new way at once. A report shown stays: K mode comes
// after it by itself
void btype_redraw(Computer* comp) {
	if (!bt_here(comp)) return;
	int v = bt_rd(comp, TV_FLAG);
	if (!(v & 0x20)) mem_wr_fast(comp->mem, TV_FLAG, v | 0x08);
}

void btype_fetch(Computer* comp, int adr) {
	if ((adr != BT_LETTER) && (adr != BT_CURSOR) && (adr != BT_ENTER)) return;
	if (!bt_here(comp)) return;
	CPU* cpu = comp->cpu;
	switch (adr) {
		case BT_LETTER: {		// ADD A,#A5 / RET: what L mode's code gives, less the #A5
			int c = cpu->regA;
			if ((cpu->regB == 0xff) && !(bt_rd(comp, FLAGS2) & 0x08)) c += 0x20;
			cpu->regA = (c - 0xa5) & 0xff;
			break;
		}
		case BT_CURSOR:			// JR Z after BIT 2,(HL): not K
			cpu->flgZ = 0;
			break;
		case BT_ENTER:
			bt_enter_line(comp);
			break;
	}
}
