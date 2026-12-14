; Boot block: counts the vertical blank interrupts of uaegfx.card. Every 600
; interrupts a counter at MARK is raised, so each test in bench.txt should
; take 10.0 s at 60 Hz. The picture (960x544, 8 bit) changes with every one.
	include	"offs.i"
MARK	equ	$3f0
	org	0
	dc.b	"DOS",0
	dc.l	0,880
start:	move.l	4.w,a6
	moveq	#1,d0
	moveq	#1,d1
	jsr	-648(a6)		; CacheControl
	lea	cardname(pc),a1
	moveq	#0,d0
	jsr	-552(a6)		; OpenLibrary
	move.l	d0,a5
	move.l	#8192,d0
	move.l	#$10001,d1
	jsr	-198(a6)		; AllocMem
	move.l	d0,a4			; as in rtgtest.s; 6000(a4) counter
	lea	ResolutionsList(a4),a0
	move.l	a0,8(a0)
	addq.l	#4,a0
	move.l	a0,-4(a0)
	lea	SoftInterrupt(a4),a0
	move.b	#2,8(a0)		; NT_INTERRUPT
	lea	6000(a4),a1
	move.l	a1,14(a0)
	lea	irq(pc),a1
	move.l	a1,18(a0)
	move.l	a4,a0
	exg	a5,a6
	jsr	-30(a6)			; FindCard
	move.l	a4,a0
	jsr	-36(a6)			; InitCard
	exg	a5,a6
	lea	5120(a4),a0
	move.l	a0,BitMapExtra(a4)
	move.w	#960,40(a0)
	move.w	#544,42(a0)
	lea	4096(a4),a1
	move.w	#960,18(a1)
	move.w	#544,20(a1)
	move.b	#8,22(a1)
	move.l	a4,a0
	moveq	#0,d0
	move.l	SetGC(a4),a2
	jsr	(a2)
	move.l	a4,a0
	move.l	4(a4),a1
	move.w	#960,d0
	moveq	#0,d1
	moveq	#0,d2
	moveq	#1,d7
	move.l	SetPanning(a4),a2
	jsr	(a2)
	move.l	a4,a0
	moveq	#1,d0
	move.l	SetSwitch(a4),a2
	jsr	(a2)
	move.l	a4,a0
	moveq	#1,d0
	move.l	SetInterrupt(a4),a2
	jsr	(a2)
	lea	MARK.w,a3
	move.l	#$42454e00,(a3)
	move.l	#600,d4
.loop	move.l	6000(a4),d0
	cmp.l	d4,d0
	blo.s	.loop
	add.l	#600,d4
	addq.l	#1,(a3)
	bra.s	.loop
irq	addq.l	#1,(a1)
	moveq	#0,d0
	rts
cardname dc.b	"uaegfx.card",0
