; Boot block that drives uaegfx.card without P96: shows 960x544 in 8 bit,
; 640x480 in 16 bit and 1024x768 in 32 bit, about 10 seconds each. Also
; times filling the 8 bit picture 500 times (bench.txt, test 1).
	include	"offs.i"
MARK	equ	$3f0
	org	0
	dc.b	"DOS",0
	dc.l	0,880
start:	move.l	4.w,a6
	moveq	#1,d0
	moveq	#1,d1
	jsr	-648(a6)		; CacheControl: instruction cache on
	lea	gfxname(pc),a1
	moveq	#0,d0
	jsr	-552(a6)		; OpenLibrary
	move.l	d0,a3
	lea	cardname(pc),a1
	moveq	#0,d0
	jsr	-552(a6)
	move.l	d0,a5
	move.l	#8192,d0
	move.l	#$10001,d1		; public, clear
	jsr	-198(a6)		; AllocMem
	move.l	d0,a4			; a4 BoardInfo, 4096(a4) ModeInfo, 5120(a4) BitMapExtra
	lea	ResolutionsList(a4),a0
	move.l	a0,8(a0)
	addq.l	#4,a0
	move.l	a0,-4(a0)
	move.l	a4,a0
	exg	a5,a6
	jsr	-30(a6)			; FindCard
	move.l	a4,a0
	jsr	-36(a6)			; InitCard
	exg	a5,a6
	lea	5120(a4),a0
	move.l	a0,BitMapExtra(a4)
	lea	CLUT(a4),a0		; red up, green down
	moveq	#0,d0
.clut	move.b	d0,(a0)+
	move.b	d0,d1
	not.b	d1
	move.b	d1,(a0)+
	move.b	#128,(a0)+
	addq.b	#1,d0
	bne.s	.clut
	moveq	#0,d0
	move.w	#256,d1
	move.l	a4,a0
	move.l	SetColorArray(a4),a2
	jsr	(a2)

	lea	modes(pc),a5
.mode	bsr	show
	move.l	4(a4),a0		; MemoryBase
	move.w	(a5),d4
	move.w	2(a5),d5
	cmp.w	#8,4(a5)
	bne.s	.deep
	move.l	#$42454e00,MARK.w
	move.w	#499,d3
.fill	move.l	4(a4),a0
	move.l	#960*544/16-1,d0
.f	move.l	d3,(a0)+
	move.l	d3,(a0)+
	move.l	d3,(a0)+
	move.l	d3,(a0)+
	subq.l	#1,d0
	bpl.s	.f
	dbra	d3,.fill
	addq.l	#1,MARK.w
	move.l	4(a4),a0
	moveq	#0,d1
.y8	moveq	#0,d0
.x8	move.w	d0,d2
	add.w	d1,d2
	move.b	d2,(a0)+
	addq.w	#1,d0
	cmp.w	d4,d0
	bne.s	.x8
	addq.w	#1,d1
	cmp.w	d5,d1
	bne.s	.y8
	bra.s	.wait
.deep	moveq	#0,d1			; red, green and blue ramp
.y	move.w	d1,d3
	mulu	#3,d3
	divu	d5,d3
	moveq	#0,d0
.x	moveq	#0,d2
	move.w	d0,d2
	lsr.w	#2,d2
	and.w	#255,d2
	cmp.w	#16,4(a5)
	beq.s	.x16
	move.b	sh32(pc,d3.w),d6
	lsl.l	d6,d2
	move.l	d2,(a0)+
	bra.s	.nx
.x16	move.b	dn16(pc,d3.w),d6
	lsr.w	d6,d2
	move.b	up16(pc,d3.w),d6
	lsl.w	d6,d2
	move.w	d2,(a0)+
.nx	addq.w	#1,d0
	cmp.w	d4,d0
	bne.s	.x
	addq.w	#1,d1
	cmp.w	d5,d1
	bne.s	.y
.wait	move.w	#500,d3
.w	exg	a3,a6
	jsr	-270(a6)		; WaitTOF
	exg	a3,a6
	dbra	d3,.w
	addq.l	#8,a5
	tst.w	(a5)
	bne	.mode
	lea	modes(pc),a5
	bra	.mode
sh32	dc.b	24,16,8
dn16	dc.b	3,2,3
up16	dc.b	11,5,0
	even

show	lea	4096(a4),a1
	move.w	(a5),18(a1)
	move.w	2(a5),20(a1)
	move.b	5(a5),22(a1)
	move.l	a4,a0
	moveq	#0,d0
	move.l	SetGC(a4),a2
	jsr	(a2)
	lea	5120(a4),a0
	move.w	(a5),40(a0)
	move.w	2(a5),42(a0)
	move.l	a4,a0
	move.l	4(a4),a1
	move.w	(a5),d0
	moveq	#0,d1
	moveq	#0,d2
	move.w	6(a5),d7
	ext.l	d7
	move.l	SetPanning(a4),a2
	jsr	(a2)
	move.l	a4,a0
	moveq	#1,d0
	move.l	SetSwitch(a4),a2
	jmp	(a2)

modes	dc.w	960,544,8,1		; RGBFB_CLUT
	dc.w	640,480,16,10		; RGBFB_R5G6B5
	dc.w	1024,768,32,8		; RGBFB_R8G8B8A8
	dc.w	0
gfxname	dc.b	"graphics.library",0
cardname dc.b	"uaegfx.card",0
