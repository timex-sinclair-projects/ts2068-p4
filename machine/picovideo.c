/* picovideo.c: a PicoVideo board's registers and ports (picovideo.h),
   after PicoVideo 4.6's coreB/busMain.c (MIT, J. Burrell) */

#include <string.h>

#include "picovideo.h"

picovideo_t picovideo;

const uint8_t picovideo_rgb332[ 16 ] = {
  0x00, 0x02, 0x14, 0x16, 0xa0, 0xa2, 0xb4, 0xb6,
  0x00, 0x03, 0x1c, 0x1f, 0xe0, 0xe3, 0xfc, 0xff,
};

/* globals.c's defaults */
static const uint8_t quad_default[ 4 ] = { 0x00, 0xff, 0xe0, 0xfc };

#define ADR_REG   0xbf3b
#define DAT_REG   0xff3b
#define TEXT_PORT 0x20
#define TEST_PORT 0x21
#define DF_RAM_SIZE ( 16384 * 3 )       /* the board's screen copy */
#define SCREEN_SIZE 0x4000              /* of it, the 2068's 4000h-7FFFh */

void
picovideo_reset( void )
{
  int on = picovideo.on;
  uint8_t *screen = picovideo.screen, *hi8 = picovideo.hi8;

  memset( &picovideo, 0, sizeof( picovideo ) );
  picovideo.on = on;
  picovideo.screen = screen;
  picovideo.hi8 = hi8;
  if( screen ) memset( screen, 0, SCREEN_SIZE );
  if( hi8 ) memset( hi8, 0, 2 * PICOVIDEO_HI8_PAGE );
  picovideo.gamma = 13;                 /* PicoVideoHDMI's starting values */
  picovideo.normal = 182;
  memcpy( picovideo.font, picovideo_font_default, sizeof( picovideo.font ) );
  memcpy( picovideo.quad, quad_default, sizeof( quad_default ) );
}

/* busMain.c's datAnswer: what a read of FF3Bh gives */
static uint8_t
data_answer( const uint8_t *screen )
{
  uint8_t reg = picovideo.reg;

  if( reg < 0x40 ) return picovideo.colors[ reg ];
  switch( reg ) {
  case 0x40: return picovideo.enable;
  case 0x41: return picovideo.vmode;
  case 0x43: return picovideo.mirror;
  case 0x50: return picovideo.hi_show;
  case 0x51: return picovideo.hi_write;
  case 0x52: return picovideo.hi_win;
  case 0x53: return picovideo.hi_win_base;
  case 0x54: return picovideo.gamma;
  case 0x55: return picovideo.normal;
  case 0x46: return picovideo.font[ picovideo.index & 2047 ];
  case 0x47: return picovideo.quad[ picovideo.index & 3 ];
  case 0x48: {
    unsigned i = picovideo.index < DF_RAM_SIZE ? picovideo.index : 0;
    return i < SCREEN_SIZE ? screen[ i ] : 0;
  }
  case 0x7f: return PICOVIDEO_VERSION;
  }
  return 0xff;
}

/* Port 20h: the VGA picture's sync, 640 x 480 at 60 Hz (25.175 MHz, 800
   by 525), clocked apart from the 2068: HSYNC is pixels 656-751 of each
   line, VSYNC lines 490-491. Both low during the pulse. */
static uint8_t
sync_status( uint64_t tstate_count )
{
  uint64_t ns = tstate_count * 1000000000ull / 3528000;
  uint64_t px = ns * 25175 / 1000000;
  unsigned x = px % 800, line = ( px / 800 ) % 525;
  uint8_t b = picovideo.text_status & 1;

  if( !( x >= 656 && x < 752 ) ) b |= 0x40;
  if( !( line >= 490 && line < 492 ) ) b |= 0x80;
  return b;
}

int
picovideo_in( uint16_t port, uint8_t *b, const uint8_t *screen,
              uint64_t tstate_count )
{
  if( !picovideo.on ) return 0;

  if( port == ADR_REG ) {
    *b = picovideo.reg;
  } else if( port == DAT_REG ) {
    *b = data_answer( screen );
    /* the index steps past what was read */
    if( picovideo.reg == 0x46 )
      picovideo.index = ( ( picovideo.index & 2047 ) + 1 ) & 2047;
    else if( picovideo.reg == 0x47 )
      picovideo.index = ( ( picovideo.index & 3 ) + 1 ) & 3;
    else if( picovideo.reg == 0x48 ) {
      if( picovideo.index >= DF_RAM_SIZE ) picovideo.index = 0;
      if( ++picovideo.index >= DF_RAM_SIZE ) picovideo.index = 0;
    }
  } else if( ( port & 0xff ) == TEXT_PORT ) {
    *b = sync_status( tstate_count );
  } else if( ( port & 0xff ) == TEST_PORT ) {
    *b = picovideo.test_port;
  } else {
    return 0;
  }
  return 1;
}

/* busSnoop.c's hiWinUpdate: the window's 16K, if 52h and 53h make one */
void
picovideo_window_update( void )
{
  int ok = picovideo.hi_win >= 1 && picovideo.hi_win <= PICOVIDEO_HI8_PAGE / 16384 &&
           ( picovideo.hi_win_base == 0x00 || picovideo.hi_win_base == 0x80 ||
             picovideo.hi_win_base == 0xc0 );

  picovideo.hi_window = ok && picovideo.hi8 ?
    picovideo.hi8 + ( picovideo.hi_write & 1 ) * PICOVIDEO_HI8_PAGE +
    ( picovideo.hi_win - 1 ) * 16384 : NULL;
}

int
picovideo_out( uint16_t port, uint8_t b )
{
  if( !picovideo.on ) return 0;

  if( port == ADR_REG ) {
    picovideo.reg = b;
  } else if( port == DAT_REG ) {
    uint8_t reg = picovideo.reg;
    if( reg < 0x40 ) picovideo.colors[ reg ] = b;
    else switch( reg ) {
    case 0x40: picovideo.enable = b; break;
    case 0x41: picovideo.vmode = b; break;
    case 0x42: picovideo.speccy_black = b; break;
    case 0x43: picovideo.mirror = b; break;
    case 0x50: picovideo.hi_show = b; break;
    case 0x51: picovideo.hi_write = b; picovideo_window_update(); break;
    case 0x52: picovideo.hi_win = b; picovideo_window_update(); break;
    case 0x53: picovideo.hi_win_base = b; picovideo_window_update(); break;
    case 0x54: picovideo.gamma = b; break;
    case 0x55: picovideo.normal = b; break;
    case 0x44: picovideo.index = ( picovideo.index & 0xff00 ) | b; break;
    case 0x45: picovideo.index = ( picovideo.index & 0x00ff ) | ( b << 8 ); break;
    case 0x46:
      picovideo.index &= 2047;
      picovideo.font[ picovideo.index++ ] = b;
      picovideo.index &= 2047;
      break;
    case 0x47:
      picovideo.index &= 3;
      picovideo.quad[ picovideo.index++ ] = b;
      picovideo.index &= 3;
      break;
    }
  } else if( ( port & 0xff ) == 0xe0 ) {        /* mode 9's data */
    if( picovideo.hi8 )
      picovideo.hi8[ ( picovideo.hi_write & 1 ) * PICOVIDEO_HI8_PAGE + picovideo.hi_adr ] = b;
    if( ++picovideo.hi_adr >= PICOVIDEO_HI8_PAGE ) picovideo.hi_adr = 0;
  } else if( ( port & 0xff ) == 0xe1 ) {
    picovideo.hi_adr = ( picovideo.hi_adr & 0x3ff00 ) | b;
  } else if( ( port & 0xff ) == 0xe2 ) {
    picovideo.hi_adr = ( picovideo.hi_adr & 0x300ff ) | (uint32_t)b << 8;
  } else if( ( port & 0xff ) == 0xe3 ) {
    picovideo.hi_adr = ( picovideo.hi_adr & 0x0ffff ) | (uint32_t)( b & 3 ) << 16;
    if( picovideo.hi_adr >= PICOVIDEO_HI8_PAGE ) picovideo.hi_adr = 0;
  } else if( ( port & 0xff ) == TEXT_PORT ) {
    picovideo.text_port = b;
    picovideo.text_status = 1;
  } else if( ( port & 0xff ) == TEST_PORT ) {
    picovideo.test_port = b;
  } else {
    return 0;
  }
  return 1;
}
