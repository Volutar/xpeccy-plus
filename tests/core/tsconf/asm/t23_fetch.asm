; The bitmap's DRAM words a line (FETCH=1, main.c): the bench sets VConfig, TSConfig and
; GXOffsL from outside and reads the core's count; the cpu only waits, touching nothing.
; The right answer is the Verilog's (cases.txt).
	include "common.inc"
	org #8000
	di
w:	jr w
