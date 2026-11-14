; showcase: a tour of what a TS2068 has that a ZX Spectrum doesn't, ending
; in a small game, for the ts2068-p4 video (docs/video/script.md).
;
; A code block at 32768, loaded from BASIC (showcase.tap: CLEAR 32767,
; LOAD "" CODE, RANDOMIZE USR 32768). It never goes back to BASIC: the
; second display file, which the hi-res, hi-color and two-screen scenes
; use, lies over BASIC's own workspace at 6000h. It takes the interrupt in
; IM 2, and the handler plays a three-voice tune on the AY all the way
; through.
;
;   TITLE         the standard screen, with the Timex stripes
;   64 COLUMNS    512 x 192 (SCLD mode 6), and its eight color pairs
;   HI-COLOR     one attribute per 8 x 1 pixels (mode 2), as moving bars
;   TWO SCREENS   the display file at 6000h (mode 1), flipped faster and
;                 faster
;   THREE VOICES  the AY's three volumes as bars, live
;   STARFALL      catch the falling stars: O/P or 5/8 to move
;
; SPACE skips the tour to the game. At the game's end, SPACE plays again
; and D runs the tour again. Each scene puts its number (1-7, 8 for GAME
; OVER) in SCENE, FC00h, for run_ts2068 --watch. BREAK (CAPS SHIFT and
; SPACE), at any point, stops the music and restarts the machine: BASIC's
; workspace is gone, so a cold start is the way back.
;
; sjasmplus showcase.asm  ->  showcase.bin, showcase-code.tap
; sjasmplus -DAUTOPLAY showcase.asm  ->  the same, playing itself, for the
;   video's capture (make -C demo autoplay)

        DEVICE ZXSPECTRUM48

CHARS   equ 0x5c36              ; system variable: the font, less 256
DEC     equ 0xff                ; SCLD: screen mode, hi-res colors
AYREG   equ 0xf5
AYDAT   equ 0xf6
TABLE   equ 0xfe00              ; IM 2 vectors: 257 bytes of FDh
ISRVEC  equ 0xfdfd
STACK   equ 0xfdf0

M_SCR0  equ 0                   ; the standard screen at 4000h
M_SCR1  equ 1                   ; the standard screen at 6000h
M_HICOL equ 2                   ; bitmap at 4000h, attributes at 6000h
M_HIRES equ 6                   ; 512 x 192, colors in bits 3-5

ROWLEN  equ 8                   ; frames per eighth note: 112 bpm
SCENE   equ 0xfc00

; Puts scene number n in SCENE.
        MACRO SCENE_IS n
        ld a,n
        ld (SCENE),a
        ENDM

        org 0x8000
start:  di
        ld sp,STACK
        ld hl,(CHARS)
        inc h
        ld (font),hl            ; the glyph for the space
        ld hl,TABLE
        ld de,TABLE+1
        ld bc,256
        ld (hl),high ISRVEC
        ldir
        ld a,0xc3               ; JP isr
        ld (ISRVEC),a
        ld hl,isr
        ld (ISRVEC+1),hl
        ld a,high TABLE
        ld i,a
        im 2
        call ay_init
        ei

demo:   ld sp,STACK
        call scene_title
        call scene_hires
        call scene_hicolor
        call scene_screens
        call scene_voices
        call scene_card
        jp game

; ---- the interrupt -------------------------------------------------------

isr:    push af
        push bc
        push de
        push hl
        ld hl,(frames)
        inc hl
        ld (frames),hl
        call music
        ld a,0xfe               ; BREAK: CAPS SHIFT and SPACE together
        in a,(0xfe)
        rra
        jr c,.on
        ld a,0x7f
        in a,(0xfe)
        rra
        jr nc,brk
.on:    pop hl
        pop de
        pop bc
        pop af
        ei
        reti

; Silences the AY, puts the standard screen back and cold-starts the ROM,
; which leaves the interrupt in IM 1.
brk:    call ay_init            ; all three volumes to 0
        ld a,7
        ld e,0x3f               ; and every tone and noise off
        call ayw
        xor a
        out (DEC),a
        im 1
        jp 0

frames: dw 0

; Waits BC frames. SPACE leaves for the game, from wherever this is.
wait:   halt
        ld a,0x7f
        in a,(0xfe)
        rra
        jp nc,game
        dec bc
        ld a,b
        or c
        jr nz,wait
        ret

; ---- drawing --------------------------------------------------------------

; HL = the address of pixel line A (0-191), byte C (0-31), in the display
; file whose high byte is (scrhi): 40h or 60h. B is lost.
pixaddr:
        ld b,a
        and 7
        ld h,a
        ld a,b
        rra
        rra
        rra
        and 0x18
        or h
        ld h,a
        ld a,(scrhi)
        or h
        ld h,a
        ld a,b
        rla
        rla
        and 0xe0
        or c
        ld l,a
        ret

scrhi:  db 0x40

; Clears the bitmap at (scrhi) and sets its 768 attributes to A.
cls:    push af
        ld a,(scrhi)
        ld h,a
        ld l,0
        ld d,h
        ld e,1
        ld (hl),l
        ld bc,6143
        ldir
        pop af
        inc hl
        ld d,h
        ld e,l
        inc de
        ld (hl),a
        ld bc,767
        ldir
        ret

; HL = the attribute of row B, column C, at (scrhi).
attraddr:
        ld a,b
        rrca
        rrca
        rrca
        ld l,a
        and 3
        ld h,a
        ld a,(scrhi)
        add a,0x18
        or h
        ld h,a
        ld a,l
        and 0xe0
        or c
        ld l,a
        ret

; Sets E attributes from row B, column C on, to A.
attrrun:
        push af
        call attraddr
        pop af
.l:     ld (hl),a
        inc hl
        dec e
        jr nz,.l
        ret

; DE = the glyph of character A.
glyph:  sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld de,(font)
        add hl,de
        ex de,hl
        ret

font:   dw 0

; Prints the 0-terminated text at HL at row B, column C, at (scrhi).
print:  ld a,(hl)
        or a
        ret z
        push hl
        push bc
        call putc
        pop bc
        pop hl
        inc hl
        inc c
        jr print

; Draws character A at row B, column C. B is lost.
putc:   push bc
        call glyph
        pop bc
        ld a,b
        add a,a
        add a,a
        add a,a
        push de
        call pixaddr
        pop de
draw8:  ld b,8
.l:     ld a,(de)
        ld (hl),a
        inc de
        inc h
        djnz .l
        ret

; Draws character A at 64-column row B, column C: even columns are bytes
; of the display file at 4000h, odd ones of the one at 6000h.
hputc:  ld e,a
        ld a,c
        srl a
        ld d,a
        ld a,0x40
        jr nc,.f
        ld a,0x60
.f:     ld (scrhi),a
        ld c,d
        ld a,e
        call putc
        ld a,0x40
        ld (scrhi),a
        ret

; Types the lines at HL from 64-column row B down, two characters a
; frame. Each line ends in 0; FFh ends them all.
typeout:
        ld c,0
.ch:    ld a,(hl)
        inc hl
        cp 0xff
        ret z
        or a
        jr z,.eol
        push hl
        push bc
        call hputc
        pop bc
        pop hl
        inc c
        bit 0,c
        jr nz,.ch
        push bc
        ld bc,1
        call wait
        pop bc
        jr .ch
.eol:   inc b
        jr typeout

; Prints HL at row B, column C, twice the size: each character takes two
; columns and two rows.
bigprint:
        ld a,(hl)
        or a
        ret z
        push hl
        push bc
        call bigc
        pop bc
        pop hl
        inc hl
        inc c
        inc c
        jr bigprint

bigc:   ld a,c
        ld (bc_x),a
        ld a,b
        add a,a
        add a,a
        add a,a
        ld (bc_y),a
        ld a,(hl)
        call glyph
        ld b,8
.line:  push bc
        ld a,(de)
        inc de
        push de
        ld c,a                  ; each bit twice, into DE
        ld b,8
.bit:   sla c
        rl e
        rl d
        ld a,e
        rra
        rl e
        rl d
        djnz .bit
        call .put
        call .put
        pop de
        pop bc
        djnz .line
        ret
.put:   ld a,(bc_x)
        ld c,a
        ld a,(bc_y)
        inc a
        ld (bc_y),a
        dec a
        push de
        call pixaddr
        pop de
        ld (hl),d
        inc l
        ld (hl),e
        ret

bc_x:   db 0
bc_y:   db 0

; Prints HL (0-999) as three digits at row B, column C.
prnum:  ld de,100
        call .digit
        ld de,10
        call .digit
        ld de,1
.digit: ld a,'0'-1
.l:     inc a
        or a
        sbc hl,de
        jr nc,.l
        add hl,de
        push hl
        push bc
        call putc
        pop bc
        pop hl
        inc c
        ret

; ---- TITLE -----------------------------------------------------------------

scene_title:
        SCENE_IS 1
        xor a
        out (DEC),a
        out (0xfe),a
        ld a,0x40
        ld (scrhi),a
        ld a,0x07
        call cls
        ld bc,3*256+10
        ld e,12
        ld a,0x47
        call attrrun
        ld bc,4*256+10
        ld e,12
        ld a,0x47
        call attrrun
        ld hl,t_big
        ld bc,3*256+10
        call bigprint
        ld hl,t_l1
        ld bc,7*256+6
        call print
        ld hl,t_l2
        ld bc,9*256+6
        call print
        ld hl,t_l3
        ld bc,11*256+9
        call print
        ld bc,21*256+4
        ld e,23
        ld a,0x05
        call attrrun
        ld hl,t_skip
        ld bc,21*256+4
        call print
        ; the stripes wipe in, each a little behind the one above
        xor a
.wipe:  ld (st_t),a
        ld hl,stripes
        ld b,13
.row:   ld a,(st_t)
        ld c,a
        ld a,b
        sub 13
        add a,a
        neg
        add a,c                 ; t - 2k
        cp 32
        jr nc,.next
        ld c,a
        push hl
        push bc
        call attraddr
        pop bc
        ex (sp),hl
        ld a,(hl)
        ex (sp),hl
        ld (hl),a
        pop hl
.next:  inc hl
        inc b
        ld a,b
        cp 18
        jr nz,.row
        push bc
        ld bc,1
        call wait
        pop bc
        ld a,(st_t)
        inc a
        cp 32+8
        jr nz,.wipe
        ld bc,300
        jp wait

st_t:   db 0
stripes: db 0x50,0x70,0x60,0x68,0x48     ; red, yellow, green, cyan, blue

t_big:  db "TS2068",0
t_l1:   db "TIMEX/SINCLAIR 2068",0
t_l2:   db "on an ESP32-P4 panel",0
t_l3:   db "with a TS-Pico",0
t_skip: db "SPACE skips to the game",0

; ---- 64 COLUMNS --------------------------------------------------------------

scene_hires:
        SCENE_IS 2
        ld a,0x40               ; both display files blank
        ld (scrhi),a
        xor a
        call cls
        ld a,0x60
        ld (scrhi),a
        xor a
        call cls
        ld a,0x40
        ld (scrhi),a
        ld a,M_HIRES+(6<<3)     ; yellow on blue
        out (DEC),a
        ld hl,h_text
        ld b,2
        call typeout
        ld bc,90
        call wait
        ld b,0                  ; the eight color pairs
.pair:  ld a,b
        add a,a
        add a,a
        add a,a
        add a,M_HIRES
        out (DEC),a
        push bc
        ld bc,45
        call wait
        pop bc
        inc b
        ld a,b
        cp 8
        jr nz,.pair
        ld a,M_HIRES+(6<<3)
        out (DEC),a
        ld bc,60
        jp wait

h_text: db "512 x 192: THE TS2068'S HIGH-RESOLUTION MODE",0
        db 0
        db "Sixty-four columns of text on screen at once. The bytes of two",0
        db "display files, at 4000h and 6000h, take turns across each line,",0
        db "and one OUT to port FFh switches it on.",0
        db 0
        db "A ZX Spectrum has no mode like this. The 2068 used it for word",0
        db "processors and spreadsheets, and for OS-64, which runs from a",0
        db "cartridge in the DOCK.",0
        db 0
        db "Eight color pairs, one OUT each:",0
        db 0xff

; ---- HI-COLOR -------------------------------------------------------------

scene_hicolor:
        SCENE_IS 3
        xor a
        out (0xfe),a
        ld a,0x40
        ld (scrhi),a
        xor a
        call cls                ; the bitmap; its attributes go unused
        ld hl,bars
        call hc_fill            ; the 8 x 1 attributes, before it shows
        ld a,M_HICOL
        out (DEC),a
        ld hl,c_big
        ld bc,2*256+8
        call bigprint
        ld hl,c_l1
        ld bc,7*256+1
        call print
        ld hl,c_l2
        ld bc,8*256+1
        call print
        ld hl,c_l3
        ld bc,10*256+2
        call print
        ld hl,c_l4
        ld bc,11*256+5
        call print
        ld bc,600               ; the bars climb a line a frame
        ld a,0
.anim:  push bc
        inc a
        push af
        halt
        ld l,a
        ld h,high bars
        di
        call hc_fill
        ei
        ld a,0x7f
        in a,(0xfe)
        rra
        jp nc,game
        pop af
        pop bc
        dec bc
        ld e,a
        ld a,b
        or c
        ld a,e
        jr nz,.anim
        ret

c_big:  db "HI-COLOR",0
c_l1:   db "One color attribute for every",0
c_l2:   db "8 x 1 pixels, not every 8 x 8:",0
c_l3:   db "6,144 of them, in the second",0
c_l4:   db "display file at 6000h.",0

; Sets the 6,144 attributes of mode 2 from the table at HL, one byte a
; pixel line, L counting on (and wrapping in its page) line by line. The
; text's lines are left out of the bars: the big title (lines 16-31)
; takes an ink of its own every two lines, on black, and the small text
; (lines 56-95) bright white on black. The stack writes them, 32 bytes a
; line in 16 PUSHes: about 39,500 T-states, so call it with interrupts
; off, just after a HALT.
INKS    equ 0x26575462          ; the title's inks, a nibble each
hc_fill:
        ld (hc_sp+1),sp
Y = 0
        DUP 192
        IF Y >= 16 && Y < 32
        ld de,(0x40|((INKS>>(((Y-16)>>1)*4))&7))*0x101
        ELSE
        IF Y >= 56 && Y < 96
        ld de,0x4747
        ELSE
        ld a,(hl)
        ld e,a
        ld d,a
        ENDIF
        ENDIF
        inc l
        ld sp,0x6000+((Y&0xc0)<<5)+((Y&7)<<8)+((Y&0x38)<<2)+32
        DUP 16
        push de
        EDUP
Y = Y+1
        EDUP
hc_sp:  ld sp,0
        ret

; ---- TWO SCREENS -----------------------------------------------------------

scene_screens:
        SCENE_IS 4
        xor a
        ld (shown),a
        out (0xfe),a
        ld a,0x60               ; screen 1 first, while 0 is on show
        ld (scrhi),a
        ld a,0x56               ; yellow on red
        ld hl,s_big1
        call .screen
        ld a,0x40
        ld (scrhi),a
        ld a,M_SCR0
        out (DEC),a
        ld a,0x4f               ; white on blue
        ld hl,s_big0
        call .screen
        ld hl,flips
.step:  ld c,(hl)               ; frames per flip
        inc hl
        ld b,(hl)               ; flips
        inc hl
        ld a,b
        or a
        ret z
.flip:  push bc
        push hl
        ld b,0
        call wait
        ld a,(shown)
        xor 1
        ld (shown),a
        out (DEC),a
        pop hl
        pop bc
        djnz .flip
        jr .step

.screen:
        push hl
        call cls
        pop hl
        ld bc,3*256+8
        call bigprint
        ld hl,s_l1
        ld bc,9*256+1
        call print
        ld hl,s_l2
        ld bc,10*256+2
        call print
        ld hl,s_l3
        ld bc,11*256+2
        call print
        ld hl,s_l4
        ld bc,12*256+2
        jp print

shown:  db 0
flips:  db 60,2, 30,4, 15,8, 8,16, 4,16, 2,64, 0,0

s_big0: db "SCREEN 0",0
s_big1: db "SCREEN 1",0
s_l1:   db "The 2068 has a second display",0
s_l2:   db "file, at 6000h. Draw on the",0
s_l3:   db "one that's hidden, then show",0
s_l4:   db "it with one OUT: no tearing.",0

; ---- THREE VOICES ----------------------------------------------------------

scene_voices:
        SCENE_IS 5
        xor a
        out (DEC),a
        out (0xfe),a
        ld a,0x40
        ld (scrhi),a
        ld a,0x07
        call cls
        ld hl,v_big
        ld bc,1*256+4
        call bigprint
        ld hl,v_l1
        ld bc,5*256+1
        call print
        ld hl,v_l2
        ld bc,6*256+2
        call print
        ld hl,v_l3
        ld bc,7*256+1
        call print
        ld hl,v_a
        ld bc,11*256+2
        call print
        ld hl,v_b
        ld bc,14*256+2
        call print
        ld hl,v_c
        ld bc,17*256+2
        call print
        ld bc,600
.f:     push bc
        ld bc,1
        call wait
        ld a,(vol_a)
        ld bc,11*256+12
        ld d,0x50
        call .bar
        ld a,(vol_b)
        ld bc,14*256+12
        ld d,0x60
        call .bar
        ld a,(vol_c)
        ld bc,17*256+12
        ld d,0x68
        call .bar
        pop bc
        dec bc
        ld a,b
        or c
        jr nz,.f
        ret


; A volume (0-15) as a bar of attribute D, two rows from row B, column C.
.bar:   ld e,a
        call attraddr
        push hl
        call .half
        pop hl
        ld bc,32
        add hl,bc
.half:  ld b,16
        ld c,e
.cell:  ld a,c
        or a
        ld a,d
        jr nz,.on
        xor a
        jr .st
.on:    dec c
.st:    ld (hl),a
        inc hl
        djnz .cell
        ret

v_big:  db "THREE VOICES",0
v_l1:   db "The AY-3-8912: three tones and",0
v_l2:   db "noise, at ports F5h and F6h.",0
v_l3:   db "Every note in this demo is it.",0
v_a:    db "A  tune",0
v_b:    db "B  bass",0
v_c:    db "C  chords",0

; ---- the game's title card ---------------------------------------------------

scene_card:
        SCENE_IS 6
        xor a
        out (DEC),a
        ld a,1
        out (0xfe),a
        ld a,0x40
        ld (scrhi),a
        ld a,0x0f               ; white on blue
        call cls
        ld bc,3*256+8
        ld e,16
        ld a,0x4e
        call attrrun
        ld bc,4*256+8
        ld e,16
        ld a,0x4e
        call attrrun
        ld hl,g_big
        ld bc,3*256+8
        call bigprint
        ld hl,g_l1
        ld bc,8*256+4
        call print
        ld hl,g_l2
        ld bc,10*256+1
        call print
        ld hl,g_l3
        ld bc,12*256+2
        call print
        ld hl,g_l4
        ld bc,16*256+10
        call print
        ld bc,240
        jp wait

g_big:  db "STARFALL",0
g_l1:   db "Catch the falling stars.",0
g_l2:   db "O and P, or 5 and 8, to move.",0
g_l3:   db "Three misses and it's over.",0
g_l4:   db "Get ready",0

; ---- STARFALL ----------------------------------------------------------------

NDROPS  equ 4
PROW    equ 21                  ; the paddle's row
PATTR   equ 0x78                ; bright white paper
BG      equ 0x07                ; white on black

game:   ld sp,STACK
        ei
        SCENE_IS 7
        xor a
        out (DEC),a
        ld a,1
        out (0xfe),a
        ld a,0x40
        ld (scrhi),a
        ld a,BG
        call cls
        ld bc,0*256+0
        ld e,32
        ld a,0x4e               ; the status line: yellow on blue
        call attrrun
        ld bc,22*256+0
        ld e,64                 ; the ground, two rows
        ld a,0x08
        call attrrun
        ld hl,g_score
        ld bc,0*256+1
        call print
        ld hl,g_lives
        ld bc,0*256+12
        call print
        ld hl,g_best
        ld bc,0*256+22
        call print
        ld hl,dropsv
        ld b,NDROPS*4
.clr:   ld (hl),0
        inc hl
        djnz .clr
        ld a,14
        ld (px),a
        ld hl,0
        ld (score),hl
        ld a,3
        ld (lives),a
        ld a,9
        ld (fall_rate),a
        ld (fall_t),a
        ld a,70
        ld (spawn_rate),a
        ld a,20
        ld (spawn_t),a
        xor a
        ld (catches),a
        ld (border_t),a
        ld a,r
        ld hl,(frames)
        xor l
        ld l,a
        set 0,l
        ld (seed),hl
        call draw_paddle
        call draw_status
.loop:  halt
        ld a,(border_t)
        or a
        jr z,.nb
        dec a
        ld (border_t),a
        jr nz,.nb
        ld a,1
        out (0xfe),a
.nb:    call move_paddle
        ld hl,spawn_t
        dec (hl)
        call z,spawn
        ld hl,fall_t
        dec (hl)
        call z,fall
        ld a,(lives)
        or a
        jr nz,.loop
        jp game_over

g_score: db "SCORE",0
g_lives: db "LIVES",0
g_best:  db "BEST",0

draw_paddle:
        ld a,(px)
        ld c,a
        ld b,PROW
        ld e,4
        ld a,PATTR
        jp attrrun

draw_status:
        ld hl,(score)
        ld bc,0*256+7
        call prnum
        ld a,(lives)
        add a,'0'
        ld bc,0*256+18
        call putc
        ld hl,(best)
        ld bc,0*256+27
        jp prnum

; O or 5 left, P or 8 right, a column a frame.
move_paddle:
        IFDEF AUTOPLAY
        jp autopilot
        ENDIF
        ld a,0xdf
        in a,(0xfe)
        bit 1,a
        jr z,.left
        bit 0,a
        jr z,.right
        ld a,0xf7
        in a,(0xfe)
        bit 4,a
        jr z,.left
        ld a,0xef
        in a,(0xfe)
        bit 2,a
        jr z,.right
        ret
.left:  ld a,(px)
        or a
        ret z
        add a,3
        ld c,a
        ld b,PROW
        ld e,1
        ld a,BG
        call attrrun
        ld hl,px
        dec (hl)
        ld c,(hl)
        ld b,PROW
        ld e,1
        ld a,PATTR
        jp attrrun
.right: ld a,(px)
        cp 28
        ret z
        ld c,a
        ld b,PROW
        ld e,1
        ld a,BG
        call attrrun
        ld hl,px
        inc (hl)
        ld a,(hl)
        add a,3
        ld c,a
        ld b,PROW
        ld e,1
        ld a,PATTR
        jp attrrun

        IFDEF AUTOPLAY
; Plays itself, for the video: heads for the lowest star, and after GIVEUP
; catches stands still, so the take ends on GAME OVER.
GIVEUP  equ 15
autopilot:
        ld a,(score)
        cp GIVEUP
        ret nc
        ld ix,dropsv
        ld b,NDROPS
        ld c,0                  ; the lowest row so far
        ld e,0xff               ; its column
.d:     ld a,(ix+0)
        or a
        jr z,.n
        ld a,(ix+2)
        cp c
        jr c,.n
        ld c,a
        ld e,(ix+1)
.n:     push de
        ld de,4
        add ix,de
        pop de
        djnz .d
        ld a,e
        cp 0xff
        ret z
        or a                    ; aim a column left of it
        jr z,.t
        dec a
.t:     cp 29
        jr c,.go
        ld a,28
.go:    ld hl,px
        cp (hl)
        ret z
        jp c,move_paddle.left
        jp move_paddle.right
        ENDIF

spawn:  ld a,(spawn_rate)
        ld (spawn_t),a
        ld ix,dropsv
        ld b,NDROPS
.find:  ld a,(ix+0)
        or a
        jr z,.free
        ld de,4
        add ix,de
        djnz .find
        ret
.free:  ld (ix+0),1
        call rand
        and 31
        ld (ix+1),a
        ld (ix+2),2
        call rand
        and 7
        jr nz,.col
        ld a,6
.col:   ld (ix+3),a
        jp draw_drop

; Every drop falls a row; one reaching the paddle's row is caught or lost.
fall:   ld a,(fall_rate)
        ld (fall_t),a
        ld ix,dropsv
        ld b,NDROPS
.each:  push bc
        ld a,(ix+0)
        or a
        jr z,.next
        call erase_drop
        inc (ix+2)
        ld a,(ix+2)
        cp PROW
        jr z,.land
        call draw_drop
        jr .next
.land:  ld (ix+0),0
        ld a,(px)
        ld c,a
        ld a,(ix+1)
        sub c
        cp 4
        jr c,.catch
        ld hl,lives
        dec (hl)
        ld a,2
        out (0xfe),a
        ld a,12
        ld (border_t),a
        ld hl,600
        ld de,40
        ld a,20
        call sfx
        call draw_status
        jr .next
.catch: ld hl,(score)
        inc hl
        ld (score),hl
        ld hl,300
        ld de,-12
        ld a,12
        call sfx
        ld hl,catches
        inc (hl)
        ld a,(hl)
        cp 5
        jr nz,.st
        ld (hl),0
        ld a,(fall_rate)        ; faster every five
        cp 4
        jr c,.sr
        dec a
        ld (fall_rate),a
.sr:    ld a,(spawn_rate)
        cp 30
        jr c,.st
        sub 4
        ld (spawn_rate),a
.st:    call draw_status
.next:  ld de,4
        add ix,de
        pop bc
        dec b
        jp nz,.each
        ret

; The star at the drop IX: bitmap and color.
draw_drop:
        ld a,(ix+3)
        or 0x40
        ld de,star
        jr drop_at
erase_drop:
        ld a,BG
        ld de,blank
drop_at:
        push af
        ld a,(ix+2)
        add a,a
        add a,a
        add a,a
        ld c,(ix+1)
        push de
        call pixaddr
        pop de
        call draw8
        pop af
        ld b,(ix+2)
        ld c,(ix+1)
        ld e,1
        jp attrrun

star:   db 0x18,0x18,0x7e,0x3c,0x3c,0x66,0x42,0x00
blank:  ds 8

game_over:
        SCENE_IS 8
        ld a,1                  ; the border back from a miss's red
        out (0xfe),a
        ld ix,dropsv            ; the stars still falling go
        ld b,NDROPS
.e:     push bc
        ld a,(ix+0)
        or a
        call nz,erase_drop
        ld de,4
        add ix,de
        pop bc
        djnz .e
        ld hl,(score)
        ld de,(best)
        or a
        sbc hl,de
        jr c,.nobest
        jr z,.nobest
        add hl,de
        ld (best),hl
.nobest:
        call draw_status
        ld hl,400
        ld de,30
        ld a,40
        call sfx
        ld b,8                  ; a red box
.box:   push bc
        ld a,b
        add a,7
        ld b,a
        ld c,3
        ld e,26
        ld a,0x57
        call attrrun
        pop bc
        djnz .box
        ld hl,o_big
        ld bc,9*256+7
        call bigprint
        ld hl,o_l1
        ld bc,12*256+7
        call print
        ld hl,o_l2
        ld bc,13*256+5
        call print
.rel:   halt                    ; SPACE up first
        ld a,0x7f
        in a,(0xfe)
        rra
        jr nc,.rel
.key:   halt
        ld a,0x7f
        in a,(0xfe)
        rra
        jp nc,game
        ld a,0xfd
        in a,(0xfe)
        bit 2,a
        jp z,demo
        jr .key

o_big:  db "GAME OVER",0
o_l1:   db "SPACE: play again",0
o_l2:   db "D: see the tour again",0

; A pseudo-random byte in A (xorshift, 16 bits).
rand:   ld hl,(seed)
        ld a,h
        rra
        ld a,l
        rra
        xor h
        ld h,a
        ld a,l
        rra
        ld a,h
        rra
        xor l
        ld l,a
        xor h
        ld h,a
        ld (seed),hl
        ret

seed:   dw 1
px:     db 0
score:  dw 0
best:   dw 0
lives:  db 0
fall_rate:  db 0
fall_t:     db 0
spawn_rate: db 0
spawn_t:    db 0
catches:    db 0
border_t:   db 0
dropsv: ds NDROPS*4             ; active, column, row, color

; ---- the AY ------------------------------------------------------------------

; A to register A, E its value.
ayw:    out (AYREG),a
        ld a,e
        out (AYDAT),a
        ret

ay_init:
        ld a,7
        ld e,0x38               ; three tones, no noise
        call ayw
        ld a,8
        ld e,0
        call ayw
        ld a,9
        call ayw
        ld a,10
        jp ayw

; A sound effect on voice A, over the tune: period HL, moving by DE a
; frame, for A frames.
sfx:    di
        ld (sfx_p),hl
        ld (sfx_d),de
        ld (sfx_t),a
        ei
        ret

; HL = the AY period of MIDI note A, or 0 for 0.
period: or a
        ld hl,0
        ret z
        sub 36
        add a,a
        ld l,a
        ld de,ptab
        add hl,de
        ld e,(hl)
        inc hl
        ld d,(hl)
        ex de,hl
        ret

; Once a frame, from the interrupt.
music:  ld hl,m_timer
        dec (hl)
        call z,m_row
        ld hl,a_age             ; the tune fades a little as it holds
        inc (hl)
        ld a,(hl)
        and 3
        jr nz,.a1
        ld a,(a_vol)
        cp 9
        jr c,.a1
        dec a
        ld (a_vol),a
.a1:    ld a,(frames)           ; the bass faster
        and 1
        jr nz,.b1
        ld a,(b_vol)
        cp 7
        jr c,.b1
        dec a
        ld (b_vol),a
.b1:    ld a,(m_arp)
        inc a
        cp 3
        jr c,.c1
        xor a
.c1:    ld (m_arp),a
        ; voice A: the tune, or a sound effect
        ld a,(sfx_t)
        or a
        jr z,.mel
        dec a
        ld (sfx_t),a
        ld hl,(sfx_p)
        ld de,(sfx_d)
        add hl,de
        ld (sfx_p),hl
        ld a,15
        jr .seta
.mel:   ld a,(a_note)
        call period
        ld a,(a_note)
        or a
        jr z,.seta
        ld a,(a_vol)
.seta:  ld (vol_a),a
        ld c,0
        call .tone
        ; voice B: the bass
        ld a,(b_note)
        call period
        ld a,(b_vol)
        ld (vol_b),a
        ld c,2
        call .tone
        ; voice C: the chord, a note a frame, and the drum
        ld hl,(m_chord)
        inc hl
        ld a,(m_arp)
        ld e,a
        ld d,0
        add hl,de
        ld a,(hl)
        call period
        ld a,(c_drum)
        or a
        ld b,0x38
        ld a,6
        jr z,.nodrum
        ld a,(c_drum)
        dec a
        ld (c_drum),a
        ld b,0x18               ; noise on C too
        ld a,12
.nodrum:
        ld (vol_c),a
        ld c,4
        call .tone
        ld a,6
        ld e,5
        call ayw
        ld a,7
        ld e,b
        jp ayw

; Period HL to registers C and C+1, volume A to register 8+C/2.
.tone:  push af
        ld a,c
        ld e,l
        call ayw
        ld a,c
        inc a
        ld e,h
        call ayw
        pop af
        ld e,a
        ld a,c
        srl a
        add a,8
        jp ayw

; The next eighth note.
m_row:  ld (hl),ROWLEN
        ld a,(m_bar)
        ld l,a
        ld h,0
        ld d,h
        ld e,l
        add hl,hl
        add hl,hl
        add hl,hl
        add hl,de               ; 9 bytes a bar
        ld de,song
        add hl,de
        ld a,(hl)
        push hl
        add a,a
        add a,a
        ld e,a
        ld d,0
        ld hl,chords
        add hl,de
        ld (m_chord),hl
        pop hl
        inc hl
        ld a,(m_rowi)
        ld e,a
        ld d,0
        add hl,de
        ld a,(hl)
        or a
        jr z,.bass              ; 0: the note holds
        cp 1
        jr nz,.note
        xor a                   ; 1: a rest
        ld (a_note),a
        ld (a_vol),a
        jr .bass
.note:  ld (a_note),a
        ld a,14
        ld (a_vol),a
        xor a
        ld (a_age),a
.bass:  ld hl,(m_chord)
        ld a,(m_rowi)
        rra
        ld a,(hl)               ; the root, then an octave up
        jr nc,.lo
        add a,12
.lo:    ld (b_note),a
        ld a,13
        ld (b_vol),a
        ld a,(m_rowi)
        and 3
        cp 2
        jr nz,.nodr
        ld a,4                  ; the drum on beats two and four
        ld (c_drum),a
.nodr:  ld a,(m_rowi)
        inc a
        and 7
        ld (m_rowi),a
        ret nz
        ld a,(m_bar)
        inc a
        and 7
        ld (m_bar),a
        ret

m_timer: db 1
m_rowi: db 0
m_bar:  db 0
m_arp:  db 0
m_chord: dw chords
a_note: db 0
a_vol:  db 0
a_age:  db 0
b_note: db 45
b_vol:  db 0
c_drum: db 0
vol_a:  db 0
vol_b:  db 0
vol_c:  db 0
sfx_t:  db 0
sfx_p:  dw 0
sfx_d:  dw 0

; Root (the bass), then the three notes of the arpeggio, as MIDI notes.
chords: db 45, 57,60,64         ; A minor
        db 41, 53,57,60         ; F
        db 48, 55,60,64         ; C
        db 43, 55,59,62         ; G
        db 40, 56,59,64         ; E

; Eight bars: a chord, then eight eighth notes of the tune (0 holds the
; last, 1 rests). Original, written for this demo.
song:   db 0, 76,0,74,72,74,0,76,0
        db 1, 77,0,76,74,72,0,0,1
        db 2, 72,0,74,76,79,0,76,0
        db 3, 74,0,0,0,71,0,74,0
        db 0, 81,0,79,76,77,0,76,0
        db 1, 74,0,72,74,77,0,76,74
        db 3, 71,0,72,74,76,0,74,0
        db 4, 80,0,76,0,71,0,0,1

; AY tone periods for MIDI notes 36-95: 1.764 MHz / (16 f).
ptab:   dw 1686,1591,1502,1417,1338,1263,1192,1125,1062,1002,946,893
        dw 843,796,751,709,669,631,596,563,531,501,473,446
        dw 421,398,375,354,334,316,298,281,265,251,237,223
        dw 211,199,188,177,167,158,149,141,133,125,118,112
        dw 105,99,94,89,84,79,74,70,66,63,59,56

; The hi-color bars: sixteen colors, two lines each, eight times round a
; page. Dark papers take white ink, light ones black.
        align 256
bars:   DUP 8
        db 0x17,0x17,0x57,0x57,0x70,0x70,0x30,0x30,0x20,0x20,0x60,0x60,0x68,0x68,0x28,0x28
        db 0x0f,0x0f,0x4f,0x4f,0x5f,0x5f,0x1f,0x1f,0x78,0x78,0x38,0x38,0x1f,0x1f,0x4f,0x4f
        EDUP

end:
        assert end <= SCENE

        savebin "showcase.bin",0x8000,end-0x8000
        savetap "showcase-code.tap",CODE,"showcase",0x8000,end-0x8000
