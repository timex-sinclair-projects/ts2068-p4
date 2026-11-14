; rainbow: scrolling color bars in the TS2068's hi-color mode, for the
; tutorial on timexsinclair.com (blog/hicolor-rainbow). The technique is
; the one demo/showcase.asm's HI-COLOR scene uses, on its own.
;
; A code block at 32768, loaded from BASIC (rainbow.tap: CLEAR 32767,
; LOAD "" CODE, RANDOMIZE USR 32768). SPACE restarts the machine: the
; attributes at 6000h cover BASIC's channels and program, so there's no
; BASIC to go back to.
;
; sjasmplus rainbow.asm                 ->  rainbow.bin, rainbow-code.tap
; sjasmplus -DTIMING rainbow.asm        ->  the border red while the
;                                           attributes are written

        DEVICE ZXSPECTRUM48

DEC     equ 0xff                ; the SCLD's mode port
CHARS   equ 0x5c36              ; system variable: the font, less 256
TABLE   equ 0xfe00              ; IM 2 vectors: 257 bytes of FDh
ISRVEC  equ 0xfdfd              ; where they all point
STACK   equ 0xfdf0
TEXTROW equ 11                  ; the text's character row: lines 88-95
INKS    equ 0x77546627          ; its ink on each of those 8 lines, a nibble each from the right:
                                ; red, yellow, yellow, green, cyan, white on the six the font uses

        org 0x8000
start:  di
        ld sp,STACK
        ld hl,TABLE             ; the interrupt: our own, which only returns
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

        ld hl,0x4000            ; a blank bitmap: every line shows its paper
        ld de,0x4001
        ld bc,6143
        ld (hl),l
        ldir
        ld hl,text              ; but for one row of text
        ld de,0x4000+((TEXTROW&0x18)<<8)+((TEXTROW&7)<<5)+5
        call print

        ld hl,bars              ; color the screen before showing it
        call fill
        xor a
        out (0xfe),a            ; a black border
        ld a,2                  ; mode 2: hi-color
        out (DEC),a
        ei

frame:  halt                    ; the interrupt has just run, so the next
        di                      ; is a whole frame away
        IFDEF TIMING
        ld a,2
        out (0xfe),a
        ENDIF
        ld hl,phase
        inc (hl)                ; one line further on each frame
        ld l,(hl)
        ld h,high bars
        call fill
        IFDEF TIMING
        xor a
        out (0xfe),a
        ENDIF
        ei
        ld a,0x7f               ; SPACE?
        in a,(0xfe)
        rra
        jr c,frame
        di                      ; back to the standard screen, and a cold
        xor a                   ; start
        out (DEC),a
        im 1
        jp 0

isr:    ei
        reti

phase:  db 0

; Prints the 0-terminated text at HL to the bitmap address DE, a character
; a column, from the ROM's font.
print:  ld a,(hl)
        or a
        ret z
        push hl
        push de
        sub 32
        ld l,a
        ld h,0
        add hl,hl
        add hl,hl
        add hl,hl
        ld bc,(CHARS)
        inc b                   ; CHARS points 256 bytes below the space
        add hl,bc
        ld b,8
.line:  ld a,(hl)
        ld (de),a
        inc hl
        inc d                   ; the next pixel line of the cell is 256 on
        djnz .line
        pop de
        pop hl
        inc hl
        inc e
        jr print

text:   db "HI-COLOR ON THE TS2068",0

; Writes all 6,144 attributes, one color a line, from the table at HL: L
; moves on a byte a line, wrapping round its page. The stack does the
; writing: SP is set to the end of a line's 32 attributes, and 16 PUSHes
; fill it from the right. About 39,500 T-states, so call it with
; interrupts off: an interrupt would push its return address into the
; screen.
fill:   ld (restore+1),sp
Y = 0
        DUP 192
        IF Y >= TEXTROW*8 && Y < TEXTROW*8+8
        ld de,(0x40|((INKS>>((Y-TEXTROW*8)*4))&7))*0x101
        ELSE
        ld a,(hl)
        ld e,a
        ld d,a
        ENDIF
        inc l
        ld sp,0x6000+((Y&0xc0)<<5)+((Y&7)<<8)+((Y&0x38)<<2)+32
        DUP 16
        push de
        EDUP
Y = Y+1
        EDUP
restore:
        ld sp,0
        ret

; The bars: 16 colors, 2 lines each, 8 times round a 256-byte page.
; Paper in bits 3-5, bright in bit 6; ink in bits 0-2 (white on the dark
; papers, black on the light ones, should anything land on a bar).
        align 256
bars:   DUP 8
        db 0x17,0x17,0x57,0x57,0x70,0x70,0x30,0x30,0x20,0x20,0x60,0x60,0x68,0x68,0x28,0x28
        db 0x0f,0x0f,0x4f,0x4f,0x5f,0x5f,0x1f,0x1f,0x78,0x78,0x38,0x38,0x1f,0x1f,0x4f,0x4f
        EDUP
end:
        assert end <= ISRVEC

        savebin "rainbow.bin",0x8000,end-0x8000
        savetap "rainbow-code.tap",CODE,"rainbow",0x8000,end-0x8000
