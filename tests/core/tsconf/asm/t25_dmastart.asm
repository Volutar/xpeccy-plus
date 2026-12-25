; A DMA started by OUT and by a write to its register through the FMAPS window, at 3.5 and at
; 14 MHz: the time of a loop that starts one and polls it, for LAPS=. ODD: 14 MHz is left for 3.5
; and an odd number of its ticks first, which moves nothing on the machine.
	ifndef CLK
	define CLK 2
	endif
	ifndef MEM
	define MEM 0
	endif
	ifndef ODD
	define ODD 0
	endif
CACHECF	equ #2BAF
	include "common.inc"
	org #8000
	di
	jp start
	ds #8100 - $
lap:					; #8100
	ld hl, #C427
	ld a, #01
	if MEM
	ld (hl), a
	else
	ld bc, DMACTR
	out (c), a
	endif
	DMA_WAIT
	ld sp, #7F00
	ld b, 5
l0:	push hl
	ld a, (hl)
	push de
	djnz l0
	jp lap

	IM2_STUB
start:	TSOUT SYSCONF, 2
	TSOUT PAGE3, #50
	if MEM
	TSOUT FMADDR, #1C
	endif
	TSOUT TSCONFIG, 0
	TSOUT VPAGE, #80
	TSOUT VCONFIG, #82
	TSOUT DMASAL, 0
	TSOUT DMASAH, 0
	TSOUT DMASAX, #20
	TSOUT DMADAL, 0
	TSOUT DMADAH, 0
	TSOUT DMADAX, #24
	TSOUT DMALEN, #0F
	TSOUT DMANUM, 0
	if ODD
	ld bc, SYSCONF
	xor a
	out (c), a
	inc de				; 6 T
	ret nz				; 5 T
	ld a, 2
	out (c), a
	endif
	TSOUT SYSCONF, CLK
	TSOUT CACHECF, 0
	TSOUT INTMASK, 1
	IM2_SETUP
	ld a, 0
	ei
	halt
	di
	jp lap
