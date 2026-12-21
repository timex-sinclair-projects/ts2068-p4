; The PicoVideo board's ULAplus palette and mode 7, for the host test
; (tools/host/check_picovideo.py, run_ts2068 --picovideo --call 8000h).
; Two programs from one source:
;   picovideo-plus.bin   the palette on, mode 0. Four bands of six rows,
;                        attribute tables 0-3 (bits 6-7), each cell ink 1,
;                        paper 2: left half of each band ink, right half
;                        paper. Border 5. Palette: table t's ink 1 is
;                        PLUS_INK + t, its paper 2 is PLUS_PAPER + t, table
;                        0's paper 5 (the border) BORDER_COLOR. Reads back
;                        register 7Fh to 9000h, entry 1 to 9001h, port 21h
;                        (after OUT 21h,5Ah) to 9002h.
;   picovideo-quad.bin   quad colour (OUT 255,3), as PicoVideoHDMI's
;                        pvcompat.asm step 1: colours blue, red, green,
;                        white through 44h and 47h; lines 0-95 bands 8
;                        lines tall in that order, 96-191 stripes, DF1
;                        1Bh (colours 0 1 2 3), DF2 E4h (3 2 1 0). Border 2.
;   picovideo-through.bin  register 43h: with it set, DF1's addresses
;                        written with F0h (the board's DF2 gets them); then
;                        clear, written with CCh; 64 columns (OUT 255,6).
;                        The board shows CCh then F0h in each column; the
;                        2068's own RAM holds CCh.
;   picovideo-text80.bin 80 columns (OUT 255,5), as pvcompat steps 5-6:
;                        every character A, black on white (38h); B, at
;                        row 0 column 1 and row 23 column 79, red ink on
;                        white (3Ah), and given a box through 44h-46h.
;   picovideo-hi8-0.bin, picovideo-hi8-1.bin  PicoVideoHDMI's mode 9, as
;                        its hi8test.asm steps 1-2: page 0 through the
;                        window at 0000h (the ROM's addresses), colour
;                        (y / 12) * 16 + x / 32; page 1 through port E0h,
;                        colour x + 2y, FFh on the edges. Border 1. The
;                        first shows page 0, the second page 1 (50h);
;                        50h and 53h read back to 9000h, 9001h.
;   picovideo-mode7.bin  the palette off, OUT 255,7: DF1 all ink, attribute
;                        ink 2 (red); DF2 all paper, attribute paper 4
;                        (green). With the board: red and green columns;
;                        without, the SCLD's own 7.
; All then stop with interrupts off, so the ROM leaves the screen alone.

        DEVICE NOSLOT64K

ULAREG  equ 0BF3Bh
ULADAT  equ 0FF3Bh
PLUS_INK    equ 0E0h            ; green, then E1h, E2h, E3h
PLUS_PAPER  equ 1Ch             ; red, then 1Dh-1Fh
BORDER_COLOR equ 03h            ; blue

        MACRO REG r, v
        ld bc,ULAREG
        ld a,r
        out (c),a
        ld b,high ULADAT
        ld a,v
        out (c),a
        ENDM

; ---- the palette
        ORG 8000h
plus:   di
        ld hl,4000h             ; bitmap: each line 16 bytes ink, 16 paper
        ld c,192
.line:  ld b,16
.ink:   ld (hl),0FFh
        inc hl
        djnz .ink
        ld b,16
.paper: ld (hl),0
        inc hl
        djnz .paper
        dec c
        jr nz,.line
        ld hl,5800h             ; four bands of 6 rows, tables 0-3
        ld e,0
.band:  ld a,e
        rrca
        rrca
        or 2 << 3 | 1           ; paper 2, ink 1
        ld b,6 * 32 / 2
.attr:  ld (hl),a
        inc hl
        ld (hl),a
        inc hl
        djnz .attr
        inc e
        ld a,e
        cp 4
        jr nz,.band

        ld e,0                  ; table t's ink 1 and paper 2
.pal:   ld a,e
        add a,a
        add a,a
        add a,a
        add a,a
        ld d,a                  ; 16 t
        inc a
        ld bc,ULAREG
        out (c),a
        ld b,high ULADAT
        ld a,PLUS_INK
        add a,e
        out (c),a
        ld a,d
        add a,8 + 2
        ld b,high ULAREG
        out (c),a
        ld b,high ULADAT
        ld a,PLUS_PAPER
        add a,e
        out (c),a
        inc e
        ld a,e
        cp 4
        jr nz,.pal
        REG 8 + 5, BORDER_COLOR
        REG 40h, 1              ; the palette on
        ld a,5
        out (0FEh),a

        ld bc,ULAREG            ; read back
        ld a,7Fh
        out (c),a
        ld b,high ULADAT
        in a,(c)
        ld (9000h),a
        ld b,high ULAREG
        ld a,1
        out (c),a
        ld b,high ULADAT
        in a,(c)
        ld (9001h),a
        ld a,5Ah
        out (21h),a
        in a,(21h)
        ld (9002h),a
.stop:  jr .stop

        SAVEBIN "picovideo-plus.bin", plus, $ - plus

; ---- mode 7
        ORG 8000h
mode7:  di
        ld hl,4000h             ; DF1: ink
        ld de,4001h
        ld bc,6144
        ld (hl),0FFh
        ldir
        ld hl,5800h             ; ink 2, paper 0
        ld de,5801h
        ld bc,767
        ld (hl),02h
        ldir
        ld hl,6000h             ; DF2: paper
        ld de,6001h
        ld bc,6144
        ld (hl),0
        ldir
        ld hl,7800h             ; ink 0, paper 4
        ld de,7801h
        ld bc,767
        ld (hl),4 << 3
        ldir
        ld a,7
        out (0FFh),a
.stop:  jr .stop

        SAVEBIN "picovideo-mode7.bin", mode7, $ - mode7

; ---- quad colour
        ORG 8000h
quad:   di
        REG 44h, 0
        ld bc,ULAREG
        ld a,47h
        out (c),a
        ld b,high ULADAT
        ld hl,quadCols
        ld d,4
.qc:    ld a,(hl)
        out (c),a
        inc hl
        dec d
        jr nz,.qc
        ld hl,4000h
        ld c,0
.ql:    ld a,c
        cp 96
        jr nc,.stripes
        rrca
        rrca
        rrca
        and 3
        ld e,a
        add a,a
        add a,a
        add a,e
        ld e,a
        add a,a
        add a,a
        add a,a
        add a,a
        add a,e                 ; colour * 55h
        ld d,a
        ld e,a
        jr .qput
.stripes:
        ld d,1Bh
        ld e,0E4h
.qput:  ld b,32
.qb:    ld (hl),d
        set 5,h
        ld (hl),e
        res 5,h
        inc hl
        djnz .qb
        inc c
        ld a,c
        cp 192
        jr nz,.ql
        ld a,2
        out (0FEh),a
        ld a,3
        out (0FFh),a
.stop:  jr .stop
quadCols:
        db 03h, 1Ch, 0E0h, 0FFh

        SAVEBIN "picovideo-quad.bin", quad, $ - quad

; ---- writes through to DF2 (43h)
        ORG 8000h
through: di
        REG 43h, 1
        ld hl,4000h
        ld de,4001h
        ld bc,6143
        ld (hl),0F0h
        ldir
        REG 43h, 0
        ld hl,4000h
        ld de,4001h
        ld bc,6143
        ld (hl),0CCh
        ldir
        ld a,6
        out (0FFh),a
.stop:  jr .stop

        SAVEBIN "picovideo-through.bin", through, $ - through

; ---- 80 columns
        ORG 8000h
text80: di
        ld hl,4000h             ; characters: A
        ld de,4001h
        ld bc,1919
        ld (hl),'A'
        ldir
        ld hl,4000h + 1920      ; attributes: black on white
        ld de,4000h + 1921
        ld bc,1919
        ld (hl),38h
        ldir
        ld a,'B'
        ld (4000h + 1),a
        ld (4000h + 23 * 80 + 79),a
        ld a,3Ah
        ld (4000h + 1920 + 1),a
        ld (4000h + 1920 + 23 * 80 + 79),a
        REG 44h, low ('B' * 8)  ; the font index: B's first line
        REG 45h, high ('B' * 8)
        ld bc,ULAREG
        ld a,46h
        out (c),a
        ld b,high ULADAT
        ld hl,box
        ld d,8
.fb:    ld a,(hl)
        out (c),a
        inc hl
        dec d
        jr nz,.fb
        ld a,5
        out (0FFh),a
.stop:  jr .stop
box:    db 0FFh, 81h, 81h, 81h, 81h, 81h, 81h, 0FFh

        SAVEBIN "picovideo-text80.bin", text80, $ - text80

; ---- PicoVideoHDMI's mode 9
        MACRO HI8 show
        di
        REG 51h, 0              ; page 0, through the window at 0000h
        REG 53h, 0
        ld c,0                  ; y
        ld d,0                  ; y / 12 * 16
        ld e,12                 ; lines left in the block row
        ld hl,0
.y0:    ld a,c
        and 31
        jr nz,.same
        push bc                 ; a new 16K part: 52h = y / 32 + 1
        ld a,c
        rlca
        rlca
        rlca
        and 7
        inc a
        ld bc,ULAREG
        push af
        ld a,52h
        out (c),a
        pop af
        ld b,high ULADAT
        out (c),a
        pop bc
        ld hl,0
.same:  ld b,16                 ; 16 blocks of 32
        ld a,d
.blk:   push bc
        ld b,32
.px:    ld (hl),a
        inc hl
        djnz .px
        pop bc
        inc a
        djnz .blk
        dec e
        jr nz,.next0
        ld e,12
        ld a,d
        add a,16
        ld d,a
.next0: inc c
        ld a,c
        cp 192
        jr nz,.y0
        REG 52h, 0

        REG 51h, 1              ; page 1, through port E0h
        xor a
        out (0E1h),a
        out (0E2h),a
        out (0E3h),a
        ld c,0                  ; y
.y1:    ld hl,0                 ; x
.x1:    ld a,c
        or a
        jr z,.edge
        cp 191
        jr z,.edge
        ld a,h
        or l
        jr z,.edge
        ld a,h
        dec a
        jr nz,.inner
        ld a,l
        inc a
        jr z,.edge              ; x = 511
.inner: ld a,c
        add a,a
        add a,l
        jr .put
.edge:  ld a,0FFh
.put:   out (0E0h),a
        inc hl
        ld a,h
        cp 2
        jr nz,.x1
        inc c
        ld a,c
        cp 192
        jr nz,.y1

        REG 50h, show
        REG 41h, 9
        REG 40h, 1
        ld a,1
        out (0FEh),a
        ld bc,ULAREG
        ld a,50h
        out (c),a
        ld b,high ULADAT
        in a,(c)
        ld (9000h),a
        ld b,high ULAREG
        ld a,53h
        out (c),a
        ld b,high ULADAT
        in a,(c)
        ld (9001h),a
.stop:  jr .stop
        ENDM

        ORG 8000h
hi80:   HI8 0
        SAVEBIN "picovideo-hi8-0.bin", hi80, $ - hi80

        ORG 8000h
hi81:   HI8 1
        SAVEBIN "picovideo-hi8-1.bin", hi81, $ - hi81
