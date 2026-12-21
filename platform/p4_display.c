/* p4_display.c: the CrowPanel Advanced 7"'s MIPI-DSI panel.

   Board facts from Elecrow's V1.2 examples (Lesson07, bsp_illuminate.c
   and main.c) and schematic: DSI PHY powered from the P4's LDO3 at
   2.5 V; 2 data lanes at 900 Mbps; the DPI timing below; backlight PWM
   on GPIO31 at 30 kHz; the panel reset left to a software reset, as
   Elecrow does. The EK79007's start-up commands are those of Espressif's
   esp_lcd_ek79007 1.0.2 (Apache-2.0), which Elecrow uses; the driver is
   small enough that this file sends them itself rather than pulling in a
   managed component (third_party/PROVENANCE.md). */

#include <stdbool.h>
#include <string.h>

#include "driver/ledc.h"
#include "driver/ppa.h"
#include "esp_attr.h"
#include "esp_cache.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_lcd_mipi_dsi.h"
#include "esp_lcd_panel_commands.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_ldo_regulator.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "p4_display.h"

static const char *TAG = "p4_display";

#define DSI_PHY_LDO_CHANNEL 3
#define DSI_PHY_LDO_MV      2500
#define DSI_LANES           2
#define DSI_LANE_MBPS       900

#define BACKLIGHT_GPIO      31
#define BACKLIGHT_HZ        30000
/* The highest LEDC timer and channel, out of the way of machine.PWM,
   which allocates from 0 */
#define BACKLIGHT_TIMER     LEDC_TIMER_3
#define BACKLIGHT_CHANNEL   LEDC_CHANNEL_7
#define BACKLIGHT_BITS      LEDC_TIMER_11_BIT

#define TV_WIDTH            640         /* TS2068_SCREEN_WIDTH, hi-res columns */
#define TV_HEIGHT           240         /* TS2068_SCREEN_HEIGHT */

/* What's shown of it: the 256x192 screen and 4 pixels of border round it,
   264x200 in low-res pixels, each drawn 3x3 */
#define SHOW_X              56          /* hi-res columns cropped at the left */
#define SHOW_COLS           264         /* low-res pixels: 528 hi-res columns */
#define SHOW_Y              20          /* lines cropped at the top */
#define SHOW_LINES          200
#define PIC_W               P4_DISPLAY_TV_WIDTH  /* 3 * SHOW_COLS */
/* A wide line (a PicoVideo's 80 columns, P4_DISPLAY_LINE_WIDE): all 640
   columns, each 5 as 6 panel pixels, 768, centred */
#define WIDE_W              ( TV_WIDTH * 6 / 5 )
#define WIDE_X              ( ( PIC_W - WIDE_W ) / 2 )

/* EK79007 registers (esp_lcd_ek79007.c) */
#define EK79007_PAD_CONTROL 0xb2
#define EK79007_DSI_2_LANE  0x10

static const struct {
  uint8_t cmd, data, delay_ms;
} ek79007_init[] = {
  { 0x80, 0x8b, 0 },
  { 0x81, 0x78, 0 },
  { 0x82, 0x84, 0 },
  { 0x83, 0x88, 0 },
  { 0x84, 0xa8, 0 },
  { 0x85, 0xe3, 0 },
  { 0x86, 0x88, 0 },
};

/* Fuse's TS2068 colours (rgb_colours in ui/win32/win32display.c and the
   other UIs), as RGB565 */
#define RGB565( r, g, b ) \
  ( ( ( (r) & 0xf8 ) << 8 ) | ( ( (g) & 0xfc ) << 3 ) | ( (b) >> 3 ) )
static const uint16_t palette[ 16 ] = {
  RGB565(   0,   0,   0 ), RGB565(   0,   0, 192 ),
  RGB565( 192,   0,   0 ), RGB565( 192,   0, 192 ),
  RGB565(   0, 192,   0 ), RGB565(   0, 192, 192 ),
  RGB565( 192, 192,   0 ), RGB565( 192, 192, 192 ),
  RGB565(   0,   0,   0 ), RGB565(   0,   0, 255 ),
  RGB565( 255,   0,   0 ), RGB565( 255,   0, 255 ),
  RGB565(   0, 255,   0 ), RGB565(   0, 255, 255 ),
  RGB565( 255, 255,   0 ), RGB565( 255, 255, 255 ),
};

static esp_ldo_channel_handle_t phy_ldo;
static esp_lcd_dsi_bus_handle_t dsi_bus;
static esp_lcd_panel_io_handle_t dbi_io;
static esp_lcd_panel_handle_t panel;
/* Three frame buffers: one being scanned, one flipped and waiting for
   the next refresh, and one to draw into, so drawing never waits */
#define NUM_FBS P4_DISPLAY_BUFFERS
static uint16_t *fb[ NUM_FBS ];
static volatile int flipped;            /* scanned from the next refresh */
static volatile int scanning;           /* being scanned now */
static volatile uint32_t refreshes;
static uint32_t fb_lines[ NUM_FBS ][ SHOW_LINES ];  /* hash of each line held */
static uint16_t rgb332[ 256 ];        /* GGGRRRBB lines' colours */
static uint16_t palette3[ 256 ][ 3 ];   /* two hi-res pixels a and b, index
                                           ( b << 4 ) | a, as three: a, the
                                           two blended, b. Low-res: a = b */

/* Changed lines are converted to RGB565 in internal RAM, three panel
   pixels to a low-res pixel, a strip of up to STRIP_LINES consecutive
   lines at a time, and the PPA copies each strip into the frame buffer
   three times, once to each row of a line's three (tripling the lines
   without scaling: the frame buffer is treated as 200 rows of 3072
   pixels, each holding three panel rows). Two strips, so the CPU converts
   one while the PPA copies the other. The CPU never writes the frame
   buffers in PSRAM, which it can only do at about 56 MB/s. */
#define STRIP_LINES 12
static uint16_t *strip[ 2 ];
static SemaphoreHandle_t strip_free[ 2 ];
static ppa_client_handle_t ppa;
static uint8_t line_buf[ TV_WIDTH ] __attribute__(( aligned( 4 ) ));
static p4_display_stats_t stats;
static bool redraw_all;
static p4_display_side_fn side;

/* A refresh finished. On this chip (before revision 3) that's the DMA's
   end of transfer, at which it restarts on the frame buffer the last flip
   chose (esp_lcd_panel_dpi.c, mipi_dsi_dma_trans_done_cb) */
static IRAM_ATTR bool
refresh_done( esp_lcd_panel_handle_t p, esp_lcd_dpi_panel_event_data_t *e,
              void *ctx )
{
  (void)p; (void)e; (void)ctx;
  scanning = flipped;
  refreshes++;
  return false;
}

/* The PPA finished a copy. The second copy of a strip carries the strip's
   semaphore; the PPA does its transactions in order, so the first is done
   too. */
static IRAM_ATTR bool
strip_copied( ppa_client_handle_t client, ppa_event_data_t *e, void *ctx )
{
  (void)client; (void)e;
  BaseType_t woken = pdFALSE;
  if( ctx ) xSemaphoreGiveFromISR( (SemaphoreHandle_t)ctx, &woken );
  return woken == pdTRUE;
}

static esp_err_t
backlight_init( void )
{
  const ledc_timer_config_t timer = {
    .speed_mode = LEDC_LOW_SPEED_MODE,
    .duty_resolution = BACKLIGHT_BITS,
    .timer_num = BACKLIGHT_TIMER,
    .freq_hz = BACKLIGHT_HZ,
    .clk_cfg = LEDC_USE_PLL_DIV_CLK,
  };
  const ledc_channel_config_t channel = {
    .gpio_num = BACKLIGHT_GPIO,
    .speed_mode = LEDC_LOW_SPEED_MODE,
    .channel = BACKLIGHT_CHANNEL,
    .timer_sel = BACKLIGHT_TIMER,
    .duty = 0,
  };
  ESP_RETURN_ON_ERROR( ledc_timer_config( &timer ), TAG, "backlight timer" );
  return ledc_channel_config( &channel );
}

void
p4_display_backlight( int percent )
{
  if( percent < 0 ) percent = 0;
  if( percent > 100 ) percent = 100;
  ledc_set_duty( LEDC_LOW_SPEED_MODE, BACKLIGHT_CHANNEL,
                 percent * ( ( 1 << BACKLIGHT_BITS ) - 1 ) / 100 );
  ledc_update_duty( LEDC_LOW_SPEED_MODE, BACKLIGHT_CHANNEL );
}

static esp_err_t
panel_init( void )
{
  const esp_lcd_dsi_bus_config_t bus_config = {
    .bus_id = 0,
    .num_data_lanes = DSI_LANES,
    .phy_clk_src = MIPI_DSI_PHY_CLK_SRC_DEFAULT,
    .lane_bit_rate_mbps = DSI_LANE_MBPS,
  };
  ESP_RETURN_ON_ERROR( esp_lcd_new_dsi_bus( &bus_config, &dsi_bus ), TAG,
                       "DSI bus" );

  const esp_lcd_dbi_io_config_t dbi_config = {
    .virtual_channel = 0,
    .lcd_cmd_bits = 8,
    .lcd_param_bits = 8,
  };
  ESP_RETURN_ON_ERROR( esp_lcd_new_panel_io_dbi( dsi_bus, &dbi_config,
                                                 &dbi_io ), TAG, "DBI" );

  /* Elecrow's timing, except the vertical front porch. Elecrow asks for
     51 MHz, but the DPI clock is 240 MHz divided by a whole number
     (mipi_dsi_hal_host_dpi_calculate_divider), so it gets 60 MHz, and
     over 1414 x 645 that's 65.8 Hz. 61 more lines of front porch give
     1414 x 706, 60.10 Hz, against the TS2068's 60.1145 Hz. */
  const esp_lcd_dpi_panel_config_t dpi_config = {
    .virtual_channel = 0,
    .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
    .dpi_clock_freq_mhz = 60,
    .pixel_format = LCD_COLOR_PIXEL_FORMAT_RGB565,
    .num_fbs = NUM_FBS,
    .video_timing = {
      .h_size = P4_DISPLAY_WIDTH,
      .v_size = P4_DISPLAY_HEIGHT,
      .hsync_back_porch = 160,
      .hsync_pulse_width = 70,
      .hsync_front_porch = 160,
      .vsync_back_porch = 23,
      .vsync_pulse_width = 10,
      .vsync_front_porch = 73,
    },
  };
  ESP_RETURN_ON_ERROR( esp_lcd_new_panel_dpi( dsi_bus, &dpi_config, &panel ),
                       TAG, "DPI panel" );

  /* The EK79007's start-up, then the DPI video stream */
  ESP_RETURN_ON_ERROR( esp_lcd_panel_io_tx_param( dbi_io, LCD_CMD_SWRESET,
                                                  NULL, 0 ), TAG, "reset" );
  vTaskDelay( pdMS_TO_TICKS( 20 ) );
  ESP_RETURN_ON_ERROR( esp_lcd_panel_io_tx_param( dbi_io, EK79007_PAD_CONTROL,
                         (uint8_t[]){ EK79007_DSI_2_LANE }, 1 ), TAG, "lanes" );
  for( size_t i = 0; i < sizeof( ek79007_init ) / sizeof( ek79007_init[0] );
       i++ ) {
    ESP_RETURN_ON_ERROR( esp_lcd_panel_io_tx_param( dbi_io, ek79007_init[i].cmd,
                           &ek79007_init[i].data, 1 ), TAG, "init" );
  }
  ESP_RETURN_ON_ERROR( esp_lcd_panel_io_tx_param( dbi_io, LCD_CMD_SLPOUT,
                                                  NULL, 0 ), TAG, "wake" );
  vTaskDelay( pdMS_TO_TICKS( 120 ) );

  const esp_lcd_dpi_panel_event_callbacks_t cbs = {
    .on_refresh_done = refresh_done,
  };
  ESP_RETURN_ON_ERROR( esp_lcd_dpi_panel_register_event_callbacks( panel, &cbs,
                                                                   NULL ),
                       TAG, "callbacks" );
  ESP_RETURN_ON_ERROR( esp_lcd_panel_init( panel ), TAG, "DPI start" );
  return esp_lcd_dpi_panel_get_frame_buffer( panel, NUM_FBS, (void **)&fb[0],
                                             (void **)&fb[1], (void **)&fb[2] );
}

esp_err_t
p4_display_init( void )
{
  if( panel ) return ESP_OK;

  const esp_ldo_channel_config_t ldo = {
    .chan_id = DSI_PHY_LDO_CHANNEL,
    .voltage_mv = DSI_PHY_LDO_MV,
  };
  ESP_RETURN_ON_ERROR( esp_ldo_acquire_channel( &ldo, &phy_ldo ), TAG,
                       "DSI PHY LDO" );
  ESP_RETURN_ON_ERROR( backlight_init(), TAG, "backlight" );
  esp_err_t err = panel_init();
  if( err != ESP_OK ) {
    panel = NULL;
    return err;
  }

  for( int i = 0; i < 2; i++ ) {
    strip[i] = heap_caps_aligned_alloc( 64, PIC_W * STRIP_LINES * 2,
                                        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA );
    strip_free[i] = xSemaphoreCreateBinary();
    ESP_RETURN_ON_FALSE( strip[i] && strip_free[i], ESP_ERR_NO_MEM, TAG,
                         "strip" );
    xSemaphoreGive( strip_free[i] );
  }
  const ppa_client_config_t ppa_config = {
    .oper_type = PPA_OPERATION_SRM,
    .max_pending_trans_num = 6,         /* two strips, three copies each */
  };
  ESP_RETURN_ON_ERROR( ppa_register_client( &ppa_config, &ppa ), TAG, "PPA" );
  const ppa_event_callbacks_t ppa_cbs = { .on_trans_done = strip_copied };
  ESP_RETURN_ON_ERROR( ppa_client_register_event_callbacks( ppa, &ppa_cbs ),
                       TAG, "PPA callbacks" );

  size_t fb_bytes = P4_DISPLAY_WIDTH * P4_DISPLAY_HEIGHT * 2;
  for( int i = 0; i < NUM_FBS; i++ ) {
    memset( fb[i], 0, fb_bytes );
    esp_cache_msync( fb[i], fb_bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M );
    /* No line hashes to 0 (the hash is never 0), so the first frame
       draws every line */
    memset( fb_lines[i], 0, sizeof( fb_lines[i] ) );
  }
  /* GGGRRRBB as a PicoVideo's resistors make it: each level evenly from
     0 to full */
  for( int i = 0; i < 256; i++ )
    rgb332[i] = RGB565( ( ( i >> 2 ) & 7 ) * 255 / 7, ( i >> 5 ) * 255 / 7,
                        ( i & 3 ) * 255 / 3 );
  for( int i = 0; i < 256; i++ ) {
    uint16_t a = palette[ i & 0x0f ], b = palette[ i >> 4 ];
    palette3[i][0] = a;
    palette3[i][1] = ( ( a & 0xf7de ) >> 1 ) + ( ( b & 0xf7de ) >> 1 );
    palette3[i][2] = b;
  }
  flipped = scanning = 0;               /* the driver starts on fb[0] */
  memset( &stats, 0, sizeof( stats ) );
  p4_display_backlight( 80 );
  return ESP_OK;
}

/* A line's hash: never 0, so a cleared fb_lines entry never matches.
   The shown part, or all of a wide line; its flags hash in too, so
   colours 0-15 and GGGRRRBB, wide and not, hash apart. */
static uint32_t
line_hash( const uint8_t *s, int flags )
{
  int wide = flags & P4_DISPLAY_LINE_WIDE;
  const uint32_t *w = (const uint32_t *)( wide ? s : s + SHOW_X );
  int n = ( wide ? TV_WIDTH : 2 * SHOW_COLS ) / 4;
  uint32_t h = 0x811c9dc5 ^ ( flags * 0x2545f491 );
  for( int i = 0; i < n; i++ ) h = ( h ^ w[i] ) * 0x9e3779b1;
  return h | 1;
}

/* Copy strip k, holding n lines from shown line y0, into frame buffer t:
   once to each row of the three. The last copy gives the strip back when
   it's done. */
static void
copy_strip( int k, int n, int y0, int t )
{
  ppa_srm_oper_config_t op = {
    .in = {
      .buffer = strip[k],
      .pic_w = PIC_W, .pic_h = n,
      .block_w = PIC_W, .block_h = n,
      .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
    },
    .out = {
      .buffer = fb[t],
      .buffer_size = P4_DISPLAY_WIDTH * P4_DISPLAY_HEIGHT * 2,
      .pic_w = 3 * P4_DISPLAY_WIDTH, .pic_h = P4_DISPLAY_HEIGHT / 3,
      .block_offset_x = P4_DISPLAY_TV_X,
      .block_offset_y = P4_DISPLAY_TV_Y / 3 + y0,
      .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
    },
    .rotation_angle = PPA_SRM_ROTATION_ANGLE_0,
    .scale_x = 1.0, .scale_y = 1.0,
    .mode = PPA_TRANS_MODE_NON_BLOCKING,
  };
  ppa_do_scale_rotate_mirror( ppa, &op );
  op.out.block_offset_x += P4_DISPLAY_WIDTH;
  ppa_do_scale_rotate_mirror( ppa, &op );
  op.out.block_offset_x += P4_DISPLAY_WIDTH;
  op.user_data = strip_free[k];
  ppa_do_scale_rotate_mirror( ppa, &op );
  stats.strips++;
}

/* line_buf's shown part as panel pixels: each pair of hi-res columns, one
   low-res pixel, as three. Two low-res pixels at a time, six panel
   pixels, written as three words. */
static void
convert_rgb( uint16_t *d );
static void
convert_wide( uint16_t *d, int rgb );

static void
convert( uint16_t *d16, int flags )
{
  if( flags & P4_DISPLAY_LINE_WIDE ) {
    convert_wide( d16, flags & P4_DISPLAY_LINE_RGB );
    return;
  }
  if( flags & P4_DISPLAY_LINE_RGB ) {
    convert_rgb( d16 );
    return;
  }
  const uint32_t *src = (const uint32_t *)( line_buf + SHOW_X );
  uint32_t *d = (uint32_t *)d16;
  for( int x = 0; x < SHOW_COLS / 2; x++, d += 3 ) {
    uint32_t four = src[x];             /* little-endian: column 4x low */
    const uint16_t *p = palette3[ ( four & 0x0f ) | ( ( four >> 4 ) & 0xf0 ) ];
    const uint16_t *q = palette3[ ( ( four >> 16 ) & 0x0f ) | ( ( four >> 20 ) & 0xf0 ) ];
    d[0] = p[0] | ( (uint32_t)p[1] << 16 );
    d[1] = p[2] | ( (uint32_t)q[0] << 16 );
    d[2] = q[1] | ( (uint32_t)q[2] << 16 );
  }
}

/* The same for a GGGRRRBB line: each pair, left, their blend, right */
static void
convert_rgb( uint16_t *d )
{
  const uint8_t *src = line_buf + SHOW_X;
  for( int x = 0; x < SHOW_COLS; x++, src += 2, d += 3 ) {
    uint16_t a = rgb332[ src[0] ], b = rgb332[ src[1] ];
    d[0] = a;
    d[1] = a == b ? a : ( ( a & 0xf7de ) >> 1 ) + ( ( b & 0xf7de ) >> 1 );
    d[2] = b;
  }
}

/* Two panel pixels' blend, half each; and a quarter of a, three of b */
static inline uint16_t
half( uint16_t a, uint16_t b )
{
  return ( ( a & 0xf7de ) >> 1 ) + ( ( b & 0xf7de ) >> 1 );
}

static inline uint16_t
quarter( uint16_t a, uint16_t b )
{
  return half( b, half( a, b ) );
}

/* A wide line, all 640 columns, as 768 panel pixels in the middle of the
   792: each five columns a-e as six, sampled between them (a, a/4 +
   3b/4, b/2 + c/2, c/2 + d/2, 3d/4 + e/4, e), so 8-pixel characters stay
   even. The 12 pixels either side black. */
static void
convert_wide( uint16_t *d, int rgb )
{
  static uint16_t px[ TV_WIDTH ];
  for( int x = 0; x < TV_WIDTH; x++ )
    px[x] = rgb ? rgb332[ line_buf[x] ] : palette[ line_buf[x] & 0x0f ];
  memset( d, 0, WIDE_X * 2 );
  memset( d + WIDE_X + WIDE_W, 0, ( PIC_W - WIDE_X - WIDE_W ) * 2 );
  d += WIDE_X;
  for( int x = 0; x < TV_WIDTH; x += 5, d += 6 ) {
    const uint16_t *s = px + x;
    d[0] = s[0];
    d[1] = quarter( s[0], s[1] );
    d[2] = half( s[1], s[2] );
    d[3] = half( s[2], s[3] );
    d[4] = quarter( s[4], s[3] );
    d[5] = s[4];
  }
}

int
p4_display_ts2068( p4_display_line_fn render_line )
{
  if( !panel ) return 1;

  int64_t t0 = esp_timer_get_time();
  int f = flipped, s = scanning;

  if( redraw_all ) {
    for( int i = 0; i < NUM_FBS; i++ ) memset( fb_lines[i], 0, sizeof( fb_lines[i] ) );
  }

  /* Draw into the buffer that's neither scanned nor waiting. The
     interrupt can only make `scanning` equal `flipped`, so it can't
     become this one. Only the lines this buffer doesn't already hold. */
  int t = 0;
  while( t == f || t == s ) t++;

  bool changed = false;                 /* from the frame last shown */
  int first = SHOW_LINES, last = -1, converted = 0;
  int k = 0, n = 0, y0 = 0;             /* the strip being filled */
  for( int y = 0; y < SHOW_LINES; y++ ) {
    int flags = render_line( SHOW_Y + y, line_buf );
    uint32_t h = line_hash( line_buf, flags );
    if( h != fb_lines[f][y] ) changed = true;
    if( h == fb_lines[t][y] ) {
      if( n ) { copy_strip( k, n, y0, t ); k ^= 1; n = 0; }
      continue;
    }
    if( n == STRIP_LINES ) { copy_strip( k, n, y0, t ); k ^= 1; n = 0; }
    if( n == 0 ) {                      /* until the PPA has copied it */
      xSemaphoreTake( strip_free[k], portMAX_DELAY );
      y0 = y;
    }
    convert( strip[k] + n * PIC_W, flags );
    n++;
    fb_lines[t][y] = h;
    converted++;
    if( first > y ) first = y;
    last = y;
  }
  if( n ) copy_strip( k, n, y0, t );
  for( int i = 0; i < 2; i++ ) {        /* wait for the PPA */
    xSemaphoreTake( strip_free[i], portMAX_DELAY );
    xSemaphoreGive( strip_free[i] );
  }
  if( side && side( fb[t], t, f ) ) changed = true;
  if( !changed ) {
    stats.unchanged++;
    return 1;
  }
  if( f != s ) stats.replaced++;        /* the last flip never got shown */
  if( last < 0 ) first = last = 0;      /* already held: just flip */

  /* A pointer inside one of the panel's own frame buffers: no copy, and
     that buffer is scanned from the next refresh. (Its cache write-back
     finds nothing to write: the PPA wrote these rows, not the CPU.) */
  int64_t t1 = esp_timer_get_time();
  esp_lcd_panel_draw_bitmap( panel, P4_DISPLAY_TV_X, P4_DISPLAY_TV_Y + 3 * first,
                             P4_DISPLAY_TV_X + PIC_W,
                             P4_DISPLAY_TV_Y + 3 * last + 3,
                             fb[t] + ( P4_DISPLAY_TV_Y + 3 * first ) * P4_DISPLAY_WIDTH
                             + P4_DISPLAY_TV_X );
  flipped = t;

  int64_t t2 = esp_timer_get_time();
  if( t2 - t1 > stats.flip_us_max ) stats.flip_us_max = t2 - t1;
  uint32_t dt = t2 - t0;
  stats.drawn++;
  stats.lines += converted;
  stats.draw_us_total += dt;
  if( dt > stats.draw_us_max ) stats.draw_us_max = dt;
  return 0;
}

void
p4_display_get_stats( p4_display_stats_t *s )
{
  *s = stats;
  s->refreshes = refreshes;
}

void
p4_display_set_side( p4_display_side_fn fn )
{
  side = fn;
}

void
p4_display_redraw_all( int on )
{
  redraw_all = on;
}

int
p4_display_check( p4_display_line_fn render_line )
{
  if( !panel ) return -1;
  const uint16_t *f = fb[ flipped ];
  int bad = 0;
  esp_cache_msync( (void *)f, P4_DISPLAY_WIDTH * P4_DISPLAY_HEIGHT * 2,
                   ESP_CACHE_MSYNC_FLAG_DIR_M2C );
  static uint16_t want[ PIC_W ];
  for( int y = 0; y < 3 * SHOW_LINES; y++ ) {
    if( y % 3 == 0 ) {
      convert( want, render_line( SHOW_Y + y / 3, line_buf ) );
    }
    const uint16_t *row = f + ( P4_DISPLAY_TV_Y + y ) * P4_DISPLAY_WIDTH
                          + P4_DISPLAY_TV_X;
    for( int x = 0; x < PIC_W; x++ ) {
      if( row[x] != want[x] ) bad++;
    }
  }
  return bad;
}
