; ddmakit - what a ZX Spectrum Next's core does at 28 MHz and with its DMA, measured by the machine itself.
; One start, all tests, one screen of numbers, the same numbers and the raw data in ddmakit.txt beside the program.
; -DBENCH builds the same program for the simulated core: no screen, no card.
	OPT --zxnext
	DEVICE ZXSPECTRUMNEXT
SRC	equ $a000		; page 5: 2K of pattern
TEXT	equ $a800		; 24 lines of 32
SPARE	equ $ac00		; the pattern once more
CODE	equ $b000		; the 256 instructions
WIN	equ $c000		; page 28h
WPAGE	equ $28
RPAGE	equ $2a			; raw data of the C tests: 264 bytes each
STACK	equ $bfe0
	ORG $8000
start:	di
	ld sp,STACK
	nextreg $07,3
	nextreg $cc,0 : nextreg $cd,0 : nextreg $ce,0	; no interrupt may hold the DMA
	nextreg $c0,0 : nextreg $c4,0 : nextreg $c5,0 : nextreg $c6,0
	nextreg $22,4
	nextreg $54,4 : nextreg $55,5 : nextreg $56,WPAGE
	ld bc,$123b : xor a : out (c),a
	ld a,2 : out ($fe),a
	ld hl,TEXT : ld de,TEXT+1 : ld bc,767 : ld (hl),' ' : ldir
	call pattern
	ld hl,SRC : ld de,SPARE : ld bc,512 : ldir
	; --- the machine
	ld hl,TEXT : ld (pos),hl
	ld hl,t_title : call print
	ld hl,TEXT+32 : ld (pos),hl
	ld hl,regs
.reg:	ld a,(hl) : inc hl : cp $ff : jr z,.regx
	call nrrd : call hex : jr .reg
.regx:	call detect
	ld hl,t_yes : ld a,(ddma) : or a : jr nz,.y
	ld hl,t_no
.y:	call print
	; NR 07 b2, a page over 2 MB
	nextreg $07,7 : ld a,7 : call nrrd : nextreg $07,3 : call hex
	nextreg $56,$e0 : ld a,$a5 : ld (WIN),a : ld (SRC-1+$800),a : ld a,(WIN) : cp $a5 : ld a,0 : jr nz,.no
	inc a
.no:	nextreg $56,WPAGE : call hex
	; --- A
	ld hl,TEXT+64 : ld (pos),hl
	ld a,2 : call rowsA
	ld a,3 : call rowsA
	ld a,7 : call rowsA
	; --- B
	ld a,2 : call rowsB
	ld a,3 : call rowsB
	; --- C
	call rowsC
	nextreg $07,3
	nextreg $56,WPAGE
	; --- a sum over the text
	ld hl,TEXT : ld bc,TEXT+23*32-TEXT : call sum
	ld hl,TEXT+23*32 : ld (pos),hl : push de : ld hl,t_sum : call print : pop de
	ld a,d : call hexn : ld a,e : call hexn
	ld a,4 : ld (border),a
	IFDEF BENCH
	nextreg $57,$df : ld ($ffff),a
.end:	jr .end
	ELSE
	call show
	call save
	call show
	ld a,(border) : out ($fe),a
.end:	jr .end
	ENDIF

regs:	db $00,$01,$0e,$0f,$03,$05,$11,$ff
t_title: db "ddmakit 1  zxnDDMA and 28 MHz",0
t_yes:	db "yes ",0
t_no:	db "no  ",0
t_sum:	db "sum ",0
t_file:	db "  ddmakit.txt ",0
t_ok:	db "saved",0
t_bad:	db "NOT saved",0

; ------------------------------------------------ 1K at SRC: (i*7) ^ (i>>5) ^ 5A
pattern: ld hl,SRC : ld bc,0
.p:	ld d,b : ld e,c : ld a,c : add a,a : add a,c : add a,a : add a,c : ld (hl),a
	ld b,5 : bsrl de,b : ld a,e : xor (hl) : xor $5a : ld (hl),a
	inc hl : ld a,h : sub high SRC : ld b,a : ld c,l : cp 4 : jr nz,.p
	ret
; ------------------------------------------------ text
print:	ld a,(hl) : inc hl : or a : ret z
	call putc : jr print
putc:	push hl : ld hl,(pos) : ld (hl),a : inc hl : ld (pos),hl : pop hl : ret
hex:	call hexn : ld a,' ' : jr putc
hexn:	push af : swapnib : call .d : pop af
.d:	and 15 : add a,'0' : cp '9'+1 : jr c,putc
	add a,7 : jr putc
pos:	dw 0
border:	db 2
ddma:	db 0
nrrd:	push bc : ld bc,$243b : out (c),a : inc b : in a,(c) : pop bc : ret
newrow:	ld hl,(pos) : ld a,l : and 31 : ret z		; to the start of the next line
	ld de,32 : add hl,de : ld a,l : and $e0 : ld l,a : ld (pos),hl : ret
; two running sums, DE = sum2:sum1 over BC bytes from HL
sum:	ld de,0
.l:	ld a,(hl) : inc hl : add a,e : ld e,a : add a,d : ld d,a
	dec bc : ld a,b : or c : jr nz,.l
	ret

; ------------------------------------------------ is there a zxnDDMA: a byte copied to physical 0B:A7F1 or to A7F1
detect:	xor a : ld (SRC+$7f1),a : nextreg $56,$3d : ld (WIN+$7f1),a
	ld a,$5a : ld (SRC+$7f0),a
	ld hl,.d : ld bc,(.e-.d)*256+$6b : otir
	ld a,(WIN+$7f1) : nextreg $56,WPAGE
	cp $5a : ld a,0 : jr nz,.n
	inc a
.n:	ld (ddma),a : ret
.d:	db $c3,$d7,$04,$db,$0b,$df,$01,$83,$83,$83,$83,$83,$83,$83,$83
	db $7d,$f0,$a7,1,0,$14,$10,$ad,$f1,$a7,$82,$cf,$87
.e:

; ------------------------------------------------ time: CTC 0 counts 28 MHz by 16, CTC 1 counts its rounds
tstart:	ld bc,$183b : ld a,3 : out (c),a : out (c),a	; CTC 0 off first: its last round would count
	inc b : ld a,3 : out (c),a : out (c),a : ld a,$57 : out (c),a : xor a : out (c),a
	dec b : ld a,3 : out (c),a : out (c),a : ld a,7 : out (c),a : xor a : out (c),a
	ret
; HL = units of 16 cycles since tstart
tstop:	ld bc,$193b
.r:	in h,(c) : dec b : in l,(c) : inc b : in a,(c) : cp h : jr nz,.r
	ld a,l : or a : jr z,.r		; the turn of CTC 0: CTC 1 may be late
	xor a : sub h : ld h,a : xor a : sub l : ld l,a : ret	; both count down from 256
; runs (IX) at the speed in (spd), HL = time
timed:	ld a,(spd) : nextreg $07,a
	call tstart
	call .go
	call tstop
	nextreg $07,3
	ret
.go:	jp (ix)
spd:	db 0
base:	dw 0

; ------------------------------------------------ A: 20 instructions, cycles of 28 MHz each
rowsA:	ld (spd),a : call newrow
	ld hl,A_TAB : ld b,A_N
.t:	push bc
	ld a,(hl) : ld (.b5+1),a : inc hl
	push hl : xor a : call .one : ld (base),hl : pop hl	; without the instruction
	ld a,1 : call .one				; 256 of them; DE = the next entry
	push de
	ld de,(base) : or a : sbc hl,de
	call per256
	pop hl
	call hexs
	pop bc : dec b : jp nz,.t
	ret
.one:	ld (.on),a
	ld de,CODE
	call .copy			; before
	ld a,(hl) : inc hl : ld (.ins),hl : ld (.len),a
	ld a,(.on) : or a : jr z,.none
	ld b,0				; 256 times
.u:	push bc : ld hl,(.ins) : ld a,(.len) : ld c,a : ld b,0 : ldir : pop bc : djnz .u
	jr .aft
.none:	ld a,(.len) : ld c,a : ld b,0 : add hl,bc
.aft:	call .copy			; after
	ld a,$c9 : ld (de),a
	push hl
	ld ix,CODE
.b5:	ld a,0 : or a : jr z,.sram
	ld hl,CODE : ld de,$6000 : ld bc,$0200 : ldir : ld ix,$6000
.sram:	call timed
	pop de : ret
.on:	db 0
.copy:	ld a,(hl) : inc hl : or a : ret z
	ld c,a : ld b,0 : ldir : ret
.ins:	dw 0
.len:	db 0
; A = HL * 16 / 256, rounded
per256:	ld de,8 : add hl,de : ld b,4 : ex de,hl : bsrl de,b : ld a,e : ret
; " xx", 10 in a line
hexs:	push hl : push af : ld a,' ' : call putc : pop af : call hexn
	ld hl,(pos) : ld a,l : and 31 : cp 30 : call z,newrow : pop hl : ret

; ------------------------------------------------ B: 14 transfers, cycles of a byte
rowsB:	ld (spd),a : call newrow
	ld hl,B_TAB : ld b,B_N
.t:	push bc
	ld a,(hl) : inc hl : ld (.dd),a
	ld a,(hl) : inc hl : ld (.pg),a
	ld a,(hl) : inc hl : ld (.few),a
	ld a,(hl) : inc hl : ld (otirb+1),a : ld (otirh+1),hl
	ld e,a : ld d,0 : add hl,de : push hl		; the next one
	ld a,(.dd) : ld hl,ddma : cpl : or (hl) : and 1 : jr nz,.run		; needs it and it is not there: skipped
	ld a,(.dd) : or a : jr z,.run
	ld a,' ' : call putc : ld a,'-' : call putc : ld a,'-' : call putc
	ld hl,(pos) : ld a,l : and 31 : cp 30 : call z,newrow
	jr .next
.run:	ld a,(.pg) : nextreg $56,a
	pop hl : push hl : dec hl : ld (.last),hl
	ld (hl),$83 : ld ix,otirx : call timed : ld (base),hl
	ld hl,(.last) : ld (hl),$87 : ld ix,otirx : call timed
	nextreg $56,WPAGE
	ld de,(base) : or a : sbc hl,de
	ld a,(.few) : or a : jr z,.all
	add hl,hl : add hl,hl : add hl,hl		; 32 bytes: as if 256
.all:	call per256 : call hexs
.next:	pop hl : pop bc : dec b : jp nz,.t
	ret
.dd:	db 0
.pg:	db 0
.few:	db 0
.last:	dw 0
otirx:
otirh:	ld hl,0
otirb:	ld b,0
	ld c,$6b : otir : ret

; ------------------------------------------------ C: the window after a script, summed with the read-back
rowsC:	call newrow
	ld a,RPAGE : ld (.rp),a : ld hl,WIN : ld (.ra),hl
	ld hl,C_TAB : ld b,C_N
.t:	push bc
	ld a,(hl) : inc hl : ld (.dd),a
	push hl
	ld hl,WIN : ld de,WIN+1 : ld bc,511 : ld (hl),0 : ldir
	ld hl,SPARE : ld de,SRC : ld bc,512 : ldir	; a test may have written there
	pop hl
	ld a,(.dd) : or a : jr z,.do
	ld a,(ddma) : or a : jp z,.skip
.do:	call script
	nextreg $07,3
	push hl
	ld hl,t_bb : ld bc,$056b : otir		; read mask, read
	ld hl,rback : ld b,7
.rb:	in a,(c) : ld (hl),a : inc hl : djnz .rb
	ld hl,.stop : ld bc,$0b6b : otir
	nextreg $cd,0 : nextreg $c5,0 : nextreg $c0,0 : nextreg $c9,$ff
	ld hl,WIN : ld de,WORK : ld bc,256 : ldir
	ld a,(.rp) : nextreg $56,a : ld hl,WORK : ld de,(.ra) : ld bc,264 : ldir	; the raw data
	ld a,d : cp $de : jr c,.same
	ld hl,.rp : inc (hl) : ld de,WIN
.same:	ld (.ra),de
	nextreg $56,WPAGE
	ld hl,WORK : ld bc,263 : call sum
	ld a,d : call hexn : ld a,e : call hexn
	pop hl
.sep:	ld a,' ' : call putc : push hl : ld hl,(pos) : ld a,l : and 31 : cp 30 : call z,newrow : pop hl
	pop bc : dec b : jp nz,.t
	ret
.skip:	call skipscr
	ld b,4 : ld a,'-'
.m:	call putc : djnz .m
	jr .sep
.stop:	db $83,$c3,$c3,$c3,$c3,$c3,$c3,$83,$83,$83,$83
.dd:	db 0
.rp:	db 0
.ra:	dw 0
t_bb:	db $83,$83,$bb,$7f,$a7
script:	ld a,(hl) : inc hl : or a : ret z
	dec a : jr z,.s
	dec a : jr z,.n
	dec a : jr z,.w
	ld c,(hl) : inc hl : ld b,(hl) : inc hl : ld a,(hl) : inc hl : out (c),a : jr script
.s:	ld c,(hl) : inc hl : ld b,(hl) : inc hl : otir : jr script
.n:	ld a,(hl) : inc hl : ld (.r+2),a : ld a,(hl) : inc hl
.r:	nextreg $00,a
	jr script
.w:	ld b,(hl) : inc hl
.w1:	push bc : ld b,16
.w2:	djnz .w2
	pop bc : djnz .w1
	jr script
skipscr: ld a,(hl) : inc hl : or a : ret z
	dec a : jr z,.s
	dec a : jr z,.n
	dec a : jr z,.w
	inc hl
.n:	inc hl
.w:	inc hl : jr skipscr
.s:	inc hl : ld c,(hl) : ld b,0 : inc hl : add hl,bc : jr skipscr

	INCLUDE "ddmakit.inc"

	IFNDEF BENCH
; ------------------------------------------------ the screen: the font of the 48K ROM, white on blue
show:	nextreg $43,0 : nextreg $15,0 : nextreg $69,0 : nextreg $6b,0 : nextreg $68,0
	nextreg $1c,4 : nextreg $1a,0 : nextreg $1a,255 : nextreg $1a,0 : nextreg $1a,191
	nextreg $26,0 : nextreg $27,0
	nextreg $52,10 : nextreg $53,11
	nextreg $8e,3			; ROM 3
	ld hl,$5800 : ld de,$5801 : ld bc,767 : ld (hl),$4f : ldir
	ld hl,TEXT : ld de,$4000 : ld c,3
.third:	ld b,0
.ch:	push bc : push hl : push de
	ld l,(hl) : ld h,0 : add hl,hl : add hl,hl : add hl,hl : ld bc,$3c00 : add hl,bc
	ld b,8
.r:	ld a,(hl) : ld (de),a : inc hl : inc d : djnz .r
	pop de : pop hl : pop bc
	inc hl : inc e : djnz .ch
	ld a,d : add a,8 : ld d,a
	dec c : jr nz,.third
	ld a,(border) : out ($fe),a
	ret
; ------------------------------------------------ ddmakit.txt: the text by lines, then the raw data of the C tests
save:	ld hl,t_file : call print
	ld a,'*' : ld ix,.name : ld b,$0e
	rst 8 : db $9a : jr c,.bad
	ld (.h),a
	ld hl,TEXT : ld b,24
.line:	push bc : push hl : ld de,WORK : ld bc,32 : ldir : ex de,hl : ld (hl),13 : inc hl : ld (hl),10
	ld ix,WORK : ld bc,34 : call .put : pop hl : pop bc : jr c,.bad
	ld de,32 : add hl,de : djnz .line
	ld b,2 : ld a,RPAGE
.raw:	push bc : push af : nextreg $56,a : ld ix,WIN : ld bc,$2000 : call .put : pop hl : ld a,h : pop bc : jr c,.bad
	inc a : djnz .raw
	ld a,(.h) : rst 8 : db $9b : jr c,.bad
	ld hl,t_ok : jp print
.bad:	ld a,2 : ld (border),a : ld hl,t_bad : jp print
.put:	ld a,(.h) : rst 8 : db $9e : ret
.h:	db 0
.name:	db "ddmakit.txt",0
	ENDIF
WORK:	ds 257
rback	equ WORK+256
	ds 8
	ASSERT $ <= SRC
	IFNDEF BENCH
	SAVENEX OPEN "ddmakit.nex",start,STACK
	SAVENEX CORE 3,0,0
	SAVENEX AUTO
	SAVENEX CLOSE
	ENDIF
