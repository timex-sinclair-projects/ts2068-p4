/* run_ts2068: run the machine on the host for N frames and write what
   fuse-tspico's automation writes, for tools/host/compare_fuse.py.

     run_ts2068 --rom0 HOME.rom --rom1 EXROM.rom --frames N
                [--fuse-contention] [--state state.json]
                [--screen screen.ppm] [--ram ram.bin] [--time] [--bench]
                [--audio audio.raw [--rate 44100]]
                [--load-szx in.szx] [--save-szx out.szx]
                [--call ADDR code.bin] [--dock cart.dck]
                [--video video.raw|-] [--watch ADDR] [--picovideo]

   --rom1 may be 8K or 16K. A 32K TS-Pico ROM can be given as --rom alone:
   its first half is HOME, its second the EXROM. No TS-Pico is attached,
   so ports 0Eh/0Fh read FFh, as in Fuse without --tspico. --bench types
   the benchmark's BASIC loop once the ROM has booted (basic_loop.c).
   --audio writes every frame's sound as raw 16-bit mono samples in the
   host's byte order, as Fuse's --automation-capture-audio writes into its
   WAV. --load-szx restores a snapshot before the first frame (the ROMs
   still come from --rom/--rom0/--rom1); --save-szx writes one after the
   last (machine/szx.c). --call puts code.bin at ADDR once the ROM has
   booted and calls it, as RANDOMIZE USR ADDR would: it returns to where
   the ROM was waiting for a key (test/basic/q10probe.asm). --dock
   inserts a cartridge and resets, as Fuse's --dock does. --video writes
   every frame's picture as raw RGB24, 640 x 240 (a standard screen's
   pixels doubled across), to a file or, as -, to stdout, for ffmpeg at
   60.1145 frames a second. --watch prints "frame value" to stderr each
   time the byte at ADDR changes, after the frame it changed in.
   --picovideo fits a PicoVideo board (machine/picovideo.h); lines with
   its ULAplus palette in them come out in its colours, each level of
   GGGRRRBB spread evenly. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "basic_loop.h"
#include "machine.h"

static unsigned char *
load( const char *path, size_t *size )
{
  FILE *f = fopen( path, "rb" );
  unsigned char *buf;
  long n;

  if( !f ) { perror( path ); exit( 1 ); }
  fseek( f, 0, SEEK_END );
  n = ftell( f );
  fseek( f, 0, SEEK_SET );
  buf = malloc( n );
  if( fread( buf, 1, n, f ) != (size_t)n ) { perror( path ); exit( 1 ); }
  fclose( f );
  *size = n;
  return buf;
}

/* Fuse's spectrum-rgb palette, as its PNG screenshots have it */
static const unsigned char palette[ 16 ][ 3 ] = {
  { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xc0 }, { 0xc0, 0x00, 0x00 }, { 0xc0, 0x00, 0xc0 },
  { 0x00, 0xc0, 0x00 }, { 0x00, 0xc0, 0xc0 }, { 0xc0, 0xc0, 0x00 }, { 0xc0, 0xc0, 0xc0 },
  { 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0xff }, { 0xff, 0x00, 0x00 }, { 0xff, 0x00, 0xff },
  { 0x00, 0xff, 0x00 }, { 0x00, 0xff, 0xff }, { 0xff, 0xff, 0x00 }, { 0xff, 0xff, 0xff },
};

/* GGGRRRBB, a PicoVideo's colour, as 8 bits a channel: each level
   spread evenly from 0 to 255 */
static void
rgb332( unsigned char c, unsigned char *out )
{
  out[ 0 ] = ( ( c >> 2 ) & 7 ) * 255 / 7;
  out[ 1 ] = ( c >> 5 ) * 255 / 7;
  out[ 2 ] = ( c & 3 ) * 255 / 3;
}

static void
write_rgb( FILE *f )
{
  static unsigned char pixels[ TS2068_SCREEN_WIDTH * TS2068_SCREEN_HEIGHT ];
  static unsigned char rgb[ sizeof( pixels ) * 3 ];
  unsigned char line_rgb[ TS2068_SCREEN_HEIGHT ];
  size_t i;

  ts2068_render( pixels, line_rgb );
  for( i = 0; i < sizeof( pixels ); i++ )
    if( line_rgb[ i / TS2068_SCREEN_WIDTH ] & TS2068_LINE_RGB ) rgb332( pixels[ i ], rgb + 3 * i );
    else memcpy( rgb + 3 * i, palette[ pixels[ i ] ], 3 );
  fwrite( rgb, 1, sizeof( rgb ), f );
}

static void
write_screen( const char *path )
{
  FILE *f = fopen( path, "wb" );

  if( !f ) { perror( path ); exit( 1 ); }
  fprintf( f, "P6\n%d %d\n255\n", TS2068_SCREEN_WIDTH, TS2068_SCREEN_HEIGHT );
  write_rgb( f );
  fclose( f );
}

static void
write_state( const char *path, unsigned frames )
{
  ts2068_state_t s;
  FILE *f = fopen( path, "w" );

  if( !f ) { perror( path ); exit( 1 ); }
  ts2068_get_state( &s );
  fprintf( f, "{\"frames_completed\":%u,\"cpu\":{"
           "\"af\":%u,\"bc\":%u,\"de\":%u,\"hl\":%u,"
           "\"af_alt\":%u,\"bc_alt\":%u,\"de_alt\":%u,\"hl_alt\":%u,"
           "\"ix\":%u,\"iy\":%u,\"sp\":%u,\"pc\":%u,\"i\":%u,\"r\":%u,"
           "\"iff1\":%s,\"iff2\":%s,\"interrupt_mode\":%u,\"halted\":%s,"
           "\"frame_tstate\":%u},"
           "\"scld\":{\"dec\":%u,\"hsr\":%u,\"border\":%u}}\n",
           frames, s.af, s.bc, s.de, s.hl, s.af_, s.bc_, s.de_, s.hl_,
           s.ix, s.iy, s.sp, s.pc, s.i, s.r,
           s.iff1 ? "true" : "false", s.iff2 ? "true" : "false", s.im,
           s.halted ? "true" : "false", s.frame_tstate,
           s.dec, s.hsr, s.border );
  fclose( f );
}

/* --call: when, well after the ROM has booted and is waiting for a key */
#define CALL_FRAME 300

/* Put a file in memory at addr and call it: the return address pushed,
   the CPU out of HALT */
static void
call_code( unsigned addr, const char *path )
{
  size_t n, k;
  unsigned char *code = load( path, &n );
  ts2068_snap_t snap;

  for( k = 0; k < n; k++ ) ts2068_poke( addr + k, code[ k ] );
  free( code );
  ts2068_snap_get( &snap );
  snap.sp -= 2;
  ts2068_poke( snap.sp, snap.pc & 0xff );
  ts2068_poke( snap.sp + 1, snap.pc >> 8 );
  snap.pc = addr;
  snap.halted = 0;
  ts2068_snap_set( &snap );
}

int
main( int argc, char **argv )
{
  const char *rom = NULL, *rom0 = NULL, *rom1 = NULL;
  const char *state = NULL, *screen = NULL, *ramfile = NULL, *audio = NULL;
  const char *load_szx = NULL, *save_szx = NULL;
  const char *call_file = NULL, *dock = NULL, *video = NULL;
  unsigned call_addr = 0;
  int watch = -1, watched = -1;
  FILE *audio_f = NULL, *video_f = NULL;
  unsigned frames = 100, i;
  int rate = 44100;
  int timed = 0, bench = 0, picovideo = 0;
  ts2068_config_t cfg = { 0 };
  size_t n0, n1;
  unsigned char *b0, *b1;
  clock_t t0;

  for( i = 1; i < (unsigned)argc; i++ ) {
    const char *a = argv[ i ], *v = i + 1 < (unsigned)argc ? argv[ i + 1 ] : NULL;
    if( !strcmp( a, "--rom" ) && v ) { rom = v; i++; }
    else if( !strcmp( a, "--rom0" ) && v ) { rom0 = v; i++; }
    else if( !strcmp( a, "--rom1" ) && v ) { rom1 = v; i++; }
    else if( !strcmp( a, "--frames" ) && v ) { frames = strtoul( v, NULL, 0 ); i++; }
    else if( !strcmp( a, "--state" ) && v ) { state = v; i++; }
    else if( !strcmp( a, "--screen" ) && v ) { screen = v; i++; }
    else if( !strcmp( a, "--ram" ) && v ) { ramfile = v; i++; }
    else if( !strcmp( a, "--audio" ) && v ) { audio = v; i++; }
    else if( !strcmp( a, "--rate" ) && v ) { rate = atoi( v ); i++; }
    else if( !strcmp( a, "--load-szx" ) && v ) { load_szx = v; i++; }
    else if( !strcmp( a, "--save-szx" ) && v ) { save_szx = v; i++; }
    else if( !strcmp( a, "--dock" ) && v ) { dock = v; i++; }
    else if( !strcmp( a, "--video" ) && v ) { video = v; i++; }
    else if( !strcmp( a, "--watch" ) && v ) { watch = strtoul( v, NULL, 0 ) & 0xffff; i++; }
    else if( !strcmp( a, "--call" ) && v && i + 2 < (unsigned)argc ) {
      call_addr = strtoul( v, NULL, 0 ); call_file = argv[ i + 2 ]; i += 2;
    }
    else if( !strcmp( a, "--fuse-contention" ) ) cfg.fuse_dock_contention = 1;
    else if( !strcmp( a, "--time" ) ) timed = 1;
    else if( !strcmp( a, "--picovideo" ) ) picovideo = 1;
    else if( !strcmp( a, "--bench" ) ) bench = 1;
    else { fprintf( stderr, "run_ts2068: bad argument %s\n", a ); return 2; }
  }

  if( rom ) {
    b0 = load( rom, &n0 );
    if( n0 != 0x8000 ) { fprintf( stderr, "%s: not 32K\n", rom ); return 1; }
    b1 = b0 + 0x4000; n1 = 0x4000; n0 = 0x4000;
  } else if( rom0 && rom1 ) {
    b0 = load( rom0, &n0 );
    b1 = load( rom1, &n1 );
  } else {
    fprintf( stderr, "run_ts2068: --rom, or --rom0 and --rom1\n" );
    return 2;
  }
  if( n0 != 0x4000 ) { fprintf( stderr, "HOME ROM: not 16K\n" ); return 1; }

  cfg.home_rom = b0;
  cfg.exrom = b1;
  cfg.exrom_size = n1;
  if( ts2068_init( &cfg ) ) { fprintf( stderr, "EXROM: not 8K or 16K\n" ); return 1; }
  ts2068_set_picovideo( picovideo );
  if( audio ) {
    if( ts2068_sound_init( rate ) ) { fprintf( stderr, "sound: bad rate\n" ); return 1; }
    audio_f = fopen( audio, "wb" );
    if( !audio_f ) { perror( audio ); return 1; }
  }

  if( video ) {
    video_f = strcmp( video, "-" ) ? fopen( video, "wb" ) : stdout;
    if( !video_f ) { perror( video ); return 1; }
  }

  if( dock ) {
    size_t n;
    unsigned char *d = load( dock, &n );
    int err = ts2068_dock_insert( d, n );
    if( err ) { fprintf( stderr, "%s: can't insert (%d)\n", dock, err ); return 1; }
    free( d );
    ts2068_reset( 0 );
  }

  if( load_szx ) {
    size_t n;
    unsigned char *s = load( load_szx, &n );
    int err = ts2068_szx_load( s, n );
    if( err ) { fprintf( stderr, "%s: can't load (%d)\n", load_szx, err ); return 1; }
    free( s );
  }

  t0 = clock();
  for( i = 0; i < frames; i++ ) {
    if( bench ) basic_loop_frame( i );
    if( call_file && i == CALL_FRAME ) call_code( call_addr, call_file );
    ts2068_run_frame();
    if( audio_f ) {
      int count;
      const int16_t *samples = ts2068_sound_samples( &count );
      fwrite( samples, sizeof( *samples ), count, audio_f );
    }
    if( video_f ) write_rgb( video_f );
    if( watch >= 0 && ts2068_peek( watch ) != watched ) {
      watched = ts2068_peek( watch );
      fprintf( stderr, "%u %d\n", i + 1, watched );
    }
  }
  if( audio_f ) fclose( audio_f );
  if( video_f && video_f != stdout ) fclose( video_f );
  if( timed ) {
    double s = (double)( clock() - t0 ) / CLOCKS_PER_SEC;
    fprintf( stderr, "%u frames in %.3f s: %.1f us/frame, %.0fx real time\n",
             frames, s, s * 1e6 / frames, frames / 60.1145 / s );
  }

  if( state ) write_state( state, frames );
  if( screen ) write_screen( screen );
  if( save_szx ) {
    size_t size = ts2068_szx_size(), n;
    uint8_t *s = malloc( size );
    if( !s ) { perror( save_szx ); return 1; }
    n = ts2068_szx_save( s, size );
    FILE *f = fopen( save_szx, "wb" );
    if( !f || fwrite( s, 1, n, f ) != n ) { perror( save_szx ); return 1; }
    fclose( f );
    free( s );
  }
  if( ramfile ) {
    FILE *f = fopen( ramfile, "wb" );
    if( !f ) { perror( ramfile ); return 1; }
    fwrite( ts2068_home_ram(), 1, 0xc000, f );
    fclose( f );
  }
  return 0;
}
