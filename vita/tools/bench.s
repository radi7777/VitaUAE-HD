; Boot block benchmark. After each test a counter is written to MARK in chip
; RAM; the Vita frontend logs the time of every change (bench.txt).
MARK	equ	$3f0
	org	0
	dc.b	"DOS",0
	dc.l	0,880
start:	move.l	4.w,a6
	moveq	#1,d0		; instruction cache on (the JIT follows this bit)
	moveq	#1,d1
	jsr	-648(a6)	; CacheControl
	move.l	#65536,d0
	moveq	#4,d1		; MEMF_FAST
	jsr	-198(a6)	; AllocMem
	move.l	d0,a5
	jsr	-120(a6)	; Disable
	lea	MARK.w,a4
	move.l	#$42454e00,(a4)	; "BEN",0: start
; 1: arithmetic, 10 instructions x 5M
	move.l	#5000000,d7
	moveq	#3,d1
.alu	add.l	d1,d0
	eor.l	d0,d2
	lsl.l	#3,d2
	sub.l	d2,d3
	and.l	d3,d1
	or.l	#5,d1
	move.l	d3,d4
	add.l	d4,d5
	subq.l	#1,d7
	bne.s	.alu
	addq.l	#1,(a4)
; 2: copy 32 KB in fast RAM, 600 times (longwords)
	move.l	#600,d7
.copy	move.l	a5,a0
	lea	32768(a5),a1
	move.w	#1023,d6
.cp	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	move.l	(a0)+,(a1)+
	dbra	d6,.cp
	subq.l	#1,d7
	bne.s	.copy
	addq.l	#1,(a4)
; 3: subroutine calls with stack and byte/word access, 2M
	move.l	#2000000,d7
.call	bsr.s	sub
	subq.l	#1,d7
	bne.s	.call
	addq.l	#1,(a4)
; 4: FPU, 1M
	move.l	#1000000,d7
	fmove.x	#1.5,fp0
	fmove.x	#0.75,fp1
.fpu	fmove.x	fp0,fp2
	fmul.x	fp1,fp2
	fadd.x	fp0,fp2
	fmove.d	fp2,(a5)
	fadd.d	(a5),fp3
	subq.l	#1,d7
	bne.s	.fpu
	addq.l	#1,(a4)
.end	bra.s	.end
sub:	movem.l	d0-d3,-(sp)
	move.w	d7,(a5)
	move.b	1(a5),d0
	move.w	d0,2(a5)
	movem.l	(sp)+,d0-d3
	rts
