; The cpu and the DMA among the DRAM's cycles at 14 MHz (arbiter.v, zmem.v, dma.v): the time
; of a loop, lap by lap from the frame INT on, for LAPS=, which wants LAP's address.
; TEST: 0 PUSH, 1 LDIR, 2 a multiply by a table, 3 rows drawn by the DMA with the cpu polling,
; 4 LDIR into the RAM of window 0, W0WE: open to writes.
; VCFG: VConfig. CACHE: CacheConfig. SPR: 1 - sprites, 80 words of every line.
	ifndef VCFG
	define VCFG #82
	endif
	ifndef CACHE
	define CACHE 4
	endif
	ifndef W0WE
	define W0WE 0
	endif
	ifndef TEST
	define TEST 0
	endif
CACHECF	equ #2BAF
	include "common.inc"
	org #8000
	di
	jp start
	ds #8100 - $
lap:					; #8100
	if TEST = 0
	ld sp, #7F00
	ld b, 64
l0:	push hl
	push de
	push hl
	push de
	djnz l0
	endif
	if TEST = 1
	ld hl, #4000
	ld de, #6000
	ld bc, 512
	ldir
	endif
	if TEST = 4
	ld hl, #4000
	ld de, #0100
	ld bc, 512
	ldir
	endif
	if TEST = 2
	ld b, 64
l0:	ld a, b
	ld l, a
	ld h, #40
	ld e, (hl)
	inc h
	ld d, (hl)
	ld hl, 0
	rept 8
	add hl, hl
	rla
	jr nc, $ + 3
	add hl, de
	endm
	ld (#5000), hl
	djnz l0
	endif
	if TEST = 3
	ld e, 4
l0:	TSOUT DMASAL, 0
	TSOUT DMASAH, 0
	TSOUT DMASAX, #20
	TSOUT DMADAL, 0
	TSOUT DMADAH, 0
	TSOUT DMADAX, #24
	TSOUT DMALEN, #7F
	TSOUT DMANUM, 0
	TSOUT DMACTR, #01		; RAM to RAM
	DMA_WAIT
	TSOUT DMALEN, #3F
	TSOUT DMACTR, #04		; fill
	ld b, 0
	ld a, e
l1:	add a, a
	xor b
	djnz l1
	DMA_WAIT
	dec e
	jr nz, l0
	endif
	jp lap

	IM2_STUB
start:	TSOUT SYSCONF, 2
	if TEST = 4
	TSOUT PAGE0, #30
	TSOUT MEMCONF, #0C + W0WE * 2
	endif
	if SPR
	; 5 sprites of 64 dots side by side, 4 rows of them
	TSOUT PAGE3, #50
	TSOUT FMADDR, #1C
	ld ix, #C200
	ld b, 20			; the sprites to go
	ld de, 0			; d the row's Y, e X / 8
s0:	ld (ix + 0), d
	ld (ix + 1), #2E
	ld a, e
	add a, a
	add a, a
	add a, a
	ld (ix + 2), a
	ld a, e
	rlca
	rlca
	rlca
	and 1
	or #0E
	ld (ix + 3), a
	ld (ix + 4), 0
	ld (ix + 5), 0
	ld a, e
	add a, 8
	cp 40
	jr nz, s1
	ld a, d
	add a, 64
	ld d, a
	xor a
s1:	ld e, a
	push bc
	ld bc, 6
	add ix, bc
	pop bc
	djnz s0
	ld b, 65
s2:	ld (ix + 0), 0
	ld (ix + 1), 0
	push bc
	ld bc, 6
	add ix, bc
	pop bc
	djnz s2
	TSOUT FMADDR, 0
	TSOUT SGPAGE, #40
	TSOUT TSCONFIG, #80
	else
	TSOUT TSCONFIG, 0
	endif
	TSOUT VPAGE, #80
	TSOUT VCONFIG, VCFG
	TSOUT CACHECF, CACHE
	TSOUT SYSCONF, 2 + CACHE
	TSOUT INTMASK, 1
	IM2_SETUP
	ld a, 0				; HALT away from the edge of its last T
	ei
	halt
	di
	ld hl, #1234
	ld de, #5678
	jp lap
