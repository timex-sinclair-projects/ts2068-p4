/* picovideo.h: a PicoVideo board on the TS2068's bus, as its firmware 4.6
   answers it (timex-sinclair-projects/picovideo, coreB/busMain.c and
   coreV/displayProc80.c): ULAplus, its registers, and the modes it adds;
   with PicoVideoHDMI's additions (its tsVidHdmiAudio/busSnoop.c and
   colors.c), mode 9 and registers 50h-55h, on the numbers PicoVideo
   reserved for them.

   The board watches the bus and draws its own picture; fitted, the
   machine's renderer (ts2068.c's beam_copy_pv) draws that picture rather
   than the SCLD's, in Fuse's colours until the palette is on. Software
   that doesn't know the board mostly looks the same: modes 0, 1, 2 and 6
   are the SCLD's, but 64 columns has no BRIGHT and the border is port
   FE's in every mode. Its modes come from port FF too, so OUT 255,7
   gives mode 7. What the board adds:

     ULAplus      ports BF3Bh (register) and FF3Bh (data), all 16 bits of
                  the address: 64 palette entries, GGGRRRBB, at 00h-3Fh;
                  register 40h turns the palette on. The attribute's bits
                  6-7 pick one of four 16-entry tables, ink 0-7 and paper
                  8-15, FLASH and BRIGHT no longer doing what they say;
                  the border is the paper entry of table 0.
     41h          with the palette on, the mode: 0 follows port FF, 80h
                  forces mode 0, anything else forces its low nibble
     mode 7       64 columns, each 8 pixels with its own display file's
                  attribute (mode 6 uses port FF's one colour pair)
     42h          Speccy Black: bright black as black. Fuse's colours have
                  bright black black already, so it changes nothing here.
     screen       the board's own copy of HOME's 4000h-7FFFh, made from
                  the writes it sees (HSR's chunk 2 or 3 bit clear), and
                  what it draws every mode from. 43h non-zero: writes to
                  4000h-5FFFh go to the copy's DF2, not DF1, so 64
                  columns can be written without moving BASIC; the 2068's
                  own RAM still gets them.
     mode 3       quad colour: 256 x 192, two bits a pixel, each two
                  wide; line n is 32 bytes from DF1 + 32n, a byte's four
                  pixels from the left, then DF2's 32 bytes the same,
                  column by column. The four colours, GGGRRRBB, are 47h's
                  table (44h sets the index), with or without the palette.
     mode 5       80 columns: 80 x 24 characters, the codes from 4000h, 80
                  a row, their attributes 1920 bytes on (4780h), each
                  drawn from the font, 8 x 8, a whole 640-pixel line with
                  no side border; the border above and below as usual
     44h-48h      the font index and font (44h-46h), the quad-colour
                  table (47h), the screen copy read back (48h). The font
                  starts as the board's (picovideo_font.c, code page 437)
     mode 9       PicoVideoHDMI's 512 x 192, a byte a pixel (GGGRRRBB),
                  line y at y * 512 in one of two 96K pages, which go
                  black at power-on. Only through 41h (= 9, 40h on). 50h:
                  the page shown, from the next whole frame; 51h: the
                  page written. Bytes reach it through port E0h, at the
                  address OUT E1h (bits 0-7), E2h (8-15) and E3h (16-17)
                  set, which moves on after each and wraps at 96K; or
                  the window: 52h = n (1-6), and a write to the 16K from
                  53h (00h, 80h or C0h; 00h is the ROM's, which ignores
                  it) while that memory is HOME's also goes to lines
                  32(n - 1) to 32n - 1. The border is the 2068's colour,
                  not the palette's. The page is read when the line is
                  drawn, as the card scans it out.
     54h, 55h     PicoVideoHDMI's gamma x 10 (13 at first) and normal-
                  colour level (182): kept and read back, not applied
     7Fh          the firmware's version, 46h
     port 20h     IN: VGA sync, VSYNC bit 7 and HSYNC bit 6, low during
                  the pulse (640 x 480 at 60 Hz, from emulated time), and
                  bit 0 once anything has been written to the port
     port 21h     IN: the last byte written to it

   Off, none of these ports answer (they read FFh) and nothing changes. */

#ifndef PICOVIDEO_H
#define PICOVIDEO_H

#include <stdint.h>

#define PICOVIDEO_VERSION 0x46

typedef struct {
  int on;                       /* the board fitted */
  uint8_t reg;                  /* BF3Bh: the register selected */
  uint8_t colors[ 64 ];         /* the ULAplus palette, GGGRRRBB */
  uint8_t enable;               /* 40h */
  uint8_t vmode;                /* 41h */
  uint8_t speccy_black;         /* 42h */
  uint8_t mirror;               /* 43h */
  uint16_t index;               /* 44h, 45h: font, quad colour, screen copy */
  uint8_t font[ 2048 ];         /* 46h */
  uint8_t quad[ 4 ];            /* 47h */
  uint8_t text_port, text_status;       /* port 20h */
  uint8_t test_port;            /* port 21h */
  uint8_t *screen;              /* its copy of 4000h-7FFFh, 16K, while on */
  uint8_t hi_show, hi_write, hi_win, hi_win_base;     /* 50h-53h as written */
  uint8_t gamma, normal;        /* 54h, 55h */
  uint32_t hi_adr;              /* the next port E0h byte's place in the page */
  uint8_t hi_shown;             /* the page shown this frame */
  uint8_t *hi8;                 /* mode 9's two pages, while on */
  uint8_t *hi_window;           /* the window's 16K in the page written, or NULL */
} picovideo_t;

#define PICOVIDEO_HI8_PAGE ( 512 * 192 )

extern picovideo_t picovideo;

/* Power-on state. The board can't see the 2068's resets, only its power,
   so this is for a hard reset; the board stays fitted or not, and its
   screen copy is cleared, as the hard reset clears RAM. */
void picovideo_reset( void );

/* An IN or OUT the board answers: 1 (and *b for an IN), or 0 if it isn't
   one of its ports. screen is the board's copy of 4000h-7FFFh (48h); tstate_count the T-states since the hard reset, for port 20h's sync. */
int picovideo_in( uint16_t port, uint8_t *b, const uint8_t *screen,
                  uint64_t tstate_count );
int picovideo_out( uint16_t port, uint8_t b );

/* The mode 9 window again from 51h-53h, after they are set directly */
void picovideo_window_update( void );

/* The start of a frame: a new page shown from here (50h) */
static inline void
picovideo_frame( void )
{
  picovideo.hi_shown = picovideo.hi_show & 1;
}

/* The mode the board shows, 0-15, for port FF's value: port FF's mode
   unless the palette is on and 41h forces one */
static inline int
picovideo_mode( uint8_t dec )
{
  if( picovideo.enable && picovideo.vmode ) return picovideo.vmode & 0x0f;
  return dec & 0x07;
}

/* The palette in use: the board fitted and 40h non-zero */
static inline int
picovideo_ulaplus( void )
{
  return picovideo.on && picovideo.enable;
}

/* An attribute's ink and paper from the palette, as GGGRRRBB */
static inline void
picovideo_attr( uint8_t attr, uint8_t *ink, uint8_t *paper )
{
  int table = ( attr & 0xc0 ) >> 2;
  *ink = picovideo.colors[ table | ( attr & 0x07 ) ];
  *paper = picovideo.colors[ table | 8 | ( ( attr >> 3 ) & 0x07 ) ];
}

/* The attribute 64 columns stands for on the board: ink port FF's bits
   3-5, paper their complement, no BRIGHT (video_decode.h) */
static inline uint8_t
picovideo_64_attr( uint8_t dec )
{
  return ( ( ~dec ) & 0x38 ) | ( ( dec >> 3 ) & 0x07 );
}

/* The board's font at power-on (picovideo_font.c) */
extern const uint8_t picovideo_font_default[ 2048 ];

/* The 2068's 16 colours as GGGRRRBB, for a line with some of each:
   normal at level 5 of 7 (blue 2 of 3), as Fuse's 192 of 255 rounds */
extern const uint8_t picovideo_rgb332[ 16 ];

#endif /* PICOVIDEO_H */
