; What a line's sprites have time for (video_ts.v, video_ts_render.v, arbiter.v): 32 sprites
; of 64x64, each 8 dots right of and 2 lines below the one before, so the stairs' right edge
; stops where the line's time is out, and what the line was at goes into the next one.
; VCFG: VConfig, TCFG: TSConfig (tiles that show nothing take time too), CLK: SysConf's
; clock, CACHE: CacheConfig - with the cache off the halted cpu reads the DRAM every 4 T.
; SPLIT: from this raster line on the window is 360 wide (TSConfig b0).
; WRITES: a loop that reads and writes the RAM in place of the HALT.
	ifndef VCFG
	define VCFG #81
	endif
	ifndef TCFG
	define TCFG #80
	endif
	ifndef CLK
	define CLK 0
	endif
	ifndef CACHE
	define CACHE 4
	endif
TMPAGE	equ #16AF
T0GPAGE	equ #17AF
T1GPAGE	equ #18AF
CACHECF	equ #2BAF
	include "common.inc"
	org #8000
	di
	jp start
	ifdef SPLIT
	ds #8181 - $			; the interrupt comes at line SPLIT and at line 0
isr:	ld a, TCFG
	xor 1
	ld (isr + 1), a
	ld bc, TSCONFIG
	out (c), a
	rra
	ld a, SPLIT
	jr nc, is1
	xor a
is1:	ld bc, VSINTL
	out (c), a
	ei
	ret
	else
	IM2_STUB
	endif
start:	TSOUT SYSCONF, 2
	; pages #80..#88: a black bitmap and a tile with no dot
	ld a, #80
clr:	push af
	ld bc, PAGE3
	out (c), a
	ld hl, #C000
	ld de, #C001
	ld bc, #3FFF
	ld (hl), 0
	ldir
	pop af
	inc a
	cp #89
	jr nz, clr
	; the tile map: every cell is tile 1
	TSOUT PAGE3, #30
	ld hl, #C000
map:	ld (hl), 1
	inc hl
	ld (hl), 0
	inc hl
	ld a, h
	or l
	jr nz, map
	; sprite graphics: 4 dots of color 1, 4 of color 2
	TSOUT PAGE3, #40
	ld hl, #C000
gfx:	ld a, l
	and 2
	ld a, #11
	jr z, gf1
	ld a, #22
gf1:	ld (hl), a
	inc hl
	ld a, h
	or l
	jr nz, gfx
	; CRAM: a color to each entry; page #50 is nobody's
	TSOUT PAGE3, #50
	TSOUT FMADDR, #1C
	ld hl, #C000
cr:	ld a, l
	ld (hl), a
	inc hl
	ld (hl), h
	inc hl
	bit 1, h
	jr z, cr
	; 2 records that only end S0 and S1, then the sprites in S2
	ld ix, #C200
	ld b, 85
	ld de, 0			; the sprite
sp0:	ld (ix + 0), 0
	ld (ix + 1), 0
	ld a, b
	cp 84
	jr c, sp1
	ld (ix + 1), #40
	jr sp3
sp1:	ld a, e
	cp 32
	jr nc, sp3
	add a, a
	add a, 8
	ld (ix + 0), a			; Y = 8 + 2n
	ld (ix + 1), #2E
	ld l, e
	ld h, 0
	add hl, hl
	add hl, hl
	add hl, hl
	ld (ix + 2), l			; X = 8n
	ld a, h
	or #0E
	ld (ix + 3), a
	ld (ix + 4), 0
	ld a, e
	and 7
	inc a
	add a, a
	add a, a
	add a, a
	add a, a
	ld (ix + 5), a
	inc e
sp3:	push de
	ld de, 6
	add ix, de
	pop de
	djnz sp0
	TSOUT FMADDR, 0
	TSOUT VPAGE, #80
	TSOUT TMPAGE, #30
	TSOUT T0GPAGE, #88
	TSOUT T1GPAGE, #88
	TSOUT SGPAGE, #40
	TSOUT PALSEL, 0
	TSOUT BORDER, 0
	TSOUT VCONFIG, VCFG
	TSOUT TSCONFIG, TCFG
	ifdef SPLIT
	TSOUT VSINTL, SPLIT
	endif
	TSOUT INTMASK, 1
	IM2_SETUP
	TSOUT SYSCONF, CLK		; writes CacheConfig too
	TSOUT CACHECF, CACHE
	ei
	ifdef WRITES
	ld hl, #C000
lp:	ld (hl), a
	inc (hl)
	else
lp:	halt
	endif
	jr lp
