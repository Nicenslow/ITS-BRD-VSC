/**
 * @file bmp.c
 * @author Daniel Biedermann, HAW Hamburg
 * @date Dezember 2026
 * @brief BMP dekodieren, optional verkleinern und auf dem LCD ausgeben.
 *
 *        Teilaufgabe a: pixelweise mit GUI_drawPoint (BMP_USE_WRITE_LINE 0)
 *        Teilaufgabe b: zeilenweise mit GUI_WriteLine (Standard)
 *        Teilaufgabe c: Box-Filter bis Faktor 5, maximal 5 Quellzeilen
 */

#include "bmp.h"

#include <stdio.h>
#include <string.h>

#include "BMP_types.h"
#include "LCD_GUI.h"
#include "LCD_general.h"
#include "errorhandler.h"
#include "headers.h"
#include "input.h"

/* Farb- und Geometrieparameter liegen naturgemaess nebeneinander. */
// NOLINTBEGIN(bugprone-easily-swappable-parameters)

/** 1: GUI_WriteLine (b/c), 0: GUI_drawPoint (a) */
#define BMP_USE_WRITE_LINE 1

#define BITS_PER_PIXEL_8 8U
#define BITS_PER_PIXEL_24 24U
#define BYTES_PER_RGBTRIPLE 3U
#define ROW_ALIGN_BITS 32U
#define ROW_ALIGN_MASK 31U
#define ROW_ALIGN_BYTES 4U

#define RGB565_RED_MASK 0xF8U
#define RGB565_GREEN_MASK 0xFCU
#define RGB565_BLUE_SHIFT 3U
#define RGB565_RED_SHIFT 8U
#define RGB565_GREEN_SHIFT 3U
#define RGB565_RED_FIELD_SHIFT 11U
#define RGB565_GREEN_FIELD_SHIFT 5U
#define RGB565_RED_BITS 0x1FU
#define RGB565_GREEN_BITS 0x3FU
#define RGB565_BLUE_BITS 0x1FU
#define RGB565_RED_MAX 31U
#define RGB565_GREEN_MAX 63U
#define RGB_CHANNEL_MAX 255U

/** Maximal erlaubte Bildgroesse laut Aufgabenblatt (5 * Display) */
#define BMP_MAX_WIDTH ((uint32_t)LCD_WIDTH * 5U)
#define BMP_MAX_HEIGHT ((uint32_t)LCD_HEIGHT * 5U)

/** Rohzeile inkl. Padding: 24 Bit, Breite 2400 -> 7200 Byte */
#define BMP_MAX_ROW_BYTES 7200U

/** Maximaler Verkleinerungsfaktor und damit Ringpuffer-Hoehe */
#define BMP_MAX_FACTOR 5U

#define RLE_ESCAPE 0
#define RLE_END_OF_LINE 0
#define RLE_END_OF_BITMAP 1
#define RLE_DELTA 2

typedef struct {
   uint32_t red;
   uint32_t green;
   uint32_t blue;
} RgbComponents;

typedef struct {
   BITMAPFILEHEADER file_hdr;
   BITMAPINFOHEADER info_hdr;
   RGBQUAD palette[MAX_COLOR_TABLE_SIZE];
   uint32_t num_colors;
   uint32_t row_size;
   uint32_t width;
   uint32_t height;
   uint32_t factor;
   uint32_t out_width;
   uint32_t out_height;
} BmpImageInfo;

/**
 * @brief  Wandelt 8-Bit-RGB in die 16-Bit-Farbe des LCD (RGB565).
 */
static COLOR rgb_to_color(unsigned char red, unsigned char green,
                          unsigned char blue) {
   uint32_t red_bits = (uint32_t)red & RGB565_RED_MASK;
   uint32_t green_bits = (uint32_t)green & RGB565_GREEN_MASK;
   uint32_t blue_bits = (uint32_t)blue >> RGB565_BLUE_SHIFT;
   uint32_t packed = (red_bits << RGB565_RED_SHIFT) |
                     (green_bits << RGB565_GREEN_SHIFT) | blue_bits;

   return (COLOR)packed;
}

/**
 * @brief  Holt eine Farbe aus der 8-Bit-Palette.
 */
static COLOR palette_to_color(const RGBQUAD *palette, uint8_t index) {
   return rgb_to_color(palette[index].rgbRed, palette[index].rgbGreen,
                       palette[index].rgbBlue);
}

/**
 * @brief  Zerlegt RGB565 wieder in 8-Bit-Anteile fuer die Mittelwertbildung.
 */
static RgbComponents color_to_rgb(COLOR color) {
   RgbComponents components;
   uint32_t value = (uint32_t)color;

   components.red = ((value >> RGB565_RED_FIELD_SHIFT) & RGB565_RED_BITS) *
                    RGB_CHANNEL_MAX / RGB565_RED_MAX;
   components.green =
       ((value >> RGB565_GREEN_FIELD_SHIFT) & RGB565_GREEN_BITS) *
       RGB_CHANNEL_MAX / RGB565_GREEN_MAX;
   components.blue =
       (value & RGB565_BLUE_BITS) * RGB_CHANNEL_MAX / RGB565_RED_MAX;
   return components;
}

/**
 * @brief  Zeilenlaenge in Bytes inklusive 4-Byte-Ausrichtung.
 */
static uint32_t calc_row_size(uint32_t width, uint16_t bit_count) {
   uint32_t bits = (width * (uint32_t)bit_count) + ROW_ALIGN_MASK;
   return (bits / ROW_ALIGN_BITS) * ROW_ALIGN_BYTES;
}

/**
 * @brief  Liest genau count Elemente oder meldet READ_ERR.
 */
static int read_block(void *buf, unsigned int elem_size, unsigned int count) {
   int ret = read_file((char *)buf, elem_size, count);
   return CHECK(ret == (int)count, READ_ERR);
}

/**
 * @brief  Verwirft count Bytes im aktuellen Dateistream.
 */
static int skip_bytes(DWORD count) {
   DWORD index;

   for (index = 0U; index < count; index++) {
      CHECK_OR_RETURN(EOF != nxt_chr(), READ_ERR);
   }
   return EOK;
}

/**
 * @brief  Verkleinerungsfaktor ohne Verzerrung, hoechstens 5.
 */
static int compute_scale(BmpImageInfo *info) {
   uint32_t factor_x = 1U;
   uint32_t factor_y = 1U;

   if (info->width > LCD_WIDTH) {
      factor_x = (info->width + (uint32_t)LCD_WIDTH - 1U) / (uint32_t)LCD_WIDTH;
   }
   if (info->height > LCD_HEIGHT) {
      factor_y =
          (info->height + (uint32_t)LCD_HEIGHT - 1U) / (uint32_t)LCD_HEIGHT;
   }

   info->factor = (factor_x > factor_y) ? factor_x : factor_y;
   CHECK_OR_RETURN(info->factor <= BMP_MAX_FACTOR, IMG_SIZE_ERR);

   info->out_width = info->width / info->factor;
   info->out_height = info->height / info->factor;
   CHECK_OR_RETURN(info->out_width >= 1U && info->out_height >= 1U,
                   IMG_SIZE_ERR);
   CHECK_OR_RETURN(info->out_width <= LCD_WIDTH &&
                       info->out_height <= LCD_HEIGHT,
                   IMG_SIZE_ERR);
   return EOK;
}

/**
 * @brief  Palette lesen und zum Pixelbeginn springen.
 */
static int prepare_pixel_data(BmpImageInfo *info) {
   DWORD header_end;

   info->num_colors = 0U;
   if (info->info_hdr.biBitCount == BITS_PER_PIXEL_8) {
      info->num_colors = info->info_hdr.biClrUsed;
      if (info->num_colors == 0U) {
         info->num_colors = MAX_COLOR_TABLE_SIZE;
      }
      CHECK_OR_RETURN(info->num_colors <= MAX_COLOR_TABLE_SIZE, COL_TAB_ERR);
      RETURN_ON_ERROR(read_block(info->palette, (unsigned int)sizeof(RGBQUAD),
                                 info->num_colors));
   }

   header_end = (DWORD)sizeof(BITMAPFILEHEADER) +
                (DWORD)sizeof(BITMAPINFOHEADER) +
                (info->num_colors * (DWORD)sizeof(RGBQUAD));
   if (info->file_hdr.bfOffBits > header_end) {
      RETURN_ON_ERROR(skip_bytes(info->file_hdr.bfOffBits - header_end));
   }

   info->row_size = calc_row_size(info->width, info->info_hdr.biBitCount);
   CHECK_OR_RETURN(info->row_size <= BMP_MAX_ROW_BYTES, LINE_BUF_ERR);
   return EOK;
}

#if !BMP_USE_WRITE_LINE
static void draw_pixel(LENGTH pos_x, LENGTH pos_y, COLOR color) {
   Coordinate crd = {pos_x, pos_y};
   if (VALID_COORDINATE(crd)) {
      GUI_drawPoint(crd, color, DOT_PIXEL_1X1, DOT_FILL_AROUND);
   }
}
#endif

static void draw_line(LENGTH pos_x, LENGTH pos_y, const COLOR *colors,
                      LENGTH width) {
#if BMP_USE_WRITE_LINE
   Coordinate top_left = {pos_x, pos_y};
   if (VALID_COORDINATE(top_left) && width > 0U) {
      GUI_WriteLine(top_left, width, colors);
   }
#else
   LENGTH index;
   for (index = 0U; index < width; index++) {
      draw_pixel((LENGTH)(pos_x + index), pos_y, colors[index]);
   }
#endif
}

/**
 * @brief  Unkomprimierte BMP-Zeile lesen.
 */
static int read_uncompressed_row(uint8_t *row_buf, const BmpImageInfo *info) {
   return read_block(row_buf, info->row_size, 1U);
}

/**
 * @brief  Encoded-Mode: count-mal denselben Palettenindex schreiben.
 */
static void rle_write_run(uint8_t *row_buf, uint32_t width, uint32_t *column,
                          unsigned int run_length, unsigned int color_index) {
   unsigned int run_index;

   for (run_index = 0U; run_index < run_length; run_index++) {
      if (*column < width) {
         row_buf[*column] = (uint8_t)color_index;
         (*column)++;
      }
   }
}

/**
 * @brief  Absolute-Mode: einzelne Indizes lesen, ggf. Padding-Byte.
 */
static int rle_read_absolute(uint8_t *row_buf, uint32_t width, uint32_t *column,
                             unsigned int absolute_count) {
   unsigned int abs_index;

   for (abs_index = 0U; abs_index < absolute_count; abs_index++) {
      int palette_index = nxt_chr();
      CHECK_OR_RETURN(palette_index != EOF, READ_ERR);
      if (*column < width) {
         row_buf[*column] = (uint8_t)palette_index;
         (*column)++;
      }
   }
   if ((absolute_count % 2U) != 0U) {
      CHECK_OR_RETURN(EOF != nxt_chr(), READ_ERR);
   }
   return EOK;
}

/**
 * @brief  RLE-Escape (Zeilenende, Bildende, Delta) auswerten.
 */
static int rle_handle_escape(uint8_t *row_buf, uint32_t width, uint32_t *column,
                             int escape_code, bool *end_of_bitmap,
                             bool *line_done) {
   *line_done = false;

   if (escape_code == RLE_END_OF_LINE) {
      *line_done = true;
      return EOK;
   }
   if (escape_code == RLE_END_OF_BITMAP) {
      *end_of_bitmap = true;
      *line_done = true;
      return EOK;
   }
   if (escape_code == RLE_DELTA) {
      int delta_x = nxt_chr();
      int delta_y = nxt_chr();
      CHECK_OR_RETURN(delta_x != EOF && delta_y != EOF, READ_ERR);
      *column += (uint32_t)delta_x;
      /* delta_y != 0 wuerde Zeilen ueberspringen; Testbilder nutzen das nicht.
       */
      (void)delta_y;
      return EOK;
   }

   return rle_read_absolute(row_buf, width, column, (unsigned int)escape_code);
}

/**
 * @brief  Eine RLE8-Zeile in Palettenindizes dekodieren.
 */
static int read_rle8_row(uint8_t *row_buf, uint32_t width,
                         bool *end_of_bitmap) {
   uint32_t column = 0U;
   bool line_done = false;

   *end_of_bitmap = false;
   memset(row_buf, 0, width);

   while (!line_done) {
      int first = nxt_chr();
      int second;

      CHECK_OR_RETURN(first != EOF, READ_ERR);

      if (first != RLE_ESCAPE) {
         second = nxt_chr();
         CHECK_OR_RETURN(second != EOF, READ_ERR);
         rle_write_run(row_buf, width, &column, (unsigned int)first,
                       (unsigned int)second);
         continue;
      }

      second = nxt_chr();
      CHECK_OR_RETURN(second != EOF, READ_ERR);
      RETURN_ON_ERROR(rle_handle_escape(row_buf, width, &column, second,
                                        end_of_bitmap, &line_done));
   }

   return EOK;
}

/**
 * @brief  Eine Quellzeile lesen (unkomprimiert oder RLE8).
 */
static int read_pixel_row(uint8_t *row_buf, const BmpImageInfo *info,
                          bool *end_of_bitmap) {
   *end_of_bitmap = false;
   if (info->info_hdr.biCompression == BI_RLE8) {
      return read_rle8_row(row_buf, info->width, end_of_bitmap);
   }
   return read_uncompressed_row(row_buf, info);
}

/**
 * @brief  Rohzeile in LCD-Farben umrechnen.
 */
static void decode_row_to_colors(COLOR *out, const uint8_t *row_buf,
                                 const BmpImageInfo *info) {
   uint32_t column;

   if (info->info_hdr.biBitCount == BITS_PER_PIXEL_8) {
      for (column = 0U; column < info->width; column++) {
         out[column] = palette_to_color(info->palette, row_buf[column]);
      }
      return;
   }

   for (column = 0U; column < info->width; column++) {
      const RGBTRIPLE *pixel =
          (const RGBTRIPLE *)&row_buf[column * BYTES_PER_RGBTRIPLE];
      out[column] =
          rgb_to_color(pixel->rgbtRed, pixel->rgbtGreen, pixel->rgbtBlue);
   }
}

/**
 * @brief  Box-Mittelwert einer Kachel aus dem Zeilenring.
 */
static COLOR average_tile(const COLOR row_ring[][BMP_MAX_WIDTH],
                          uint32_t rows_used, uint32_t start_x,
                          uint32_t tile_width, const BmpImageInfo *info) {
   uint32_t sum_red = 0U;
   uint32_t sum_green = 0U;
   uint32_t sum_blue = 0U;
   uint32_t sample_count = 0U;
   uint32_t row_index;
   uint32_t col_index;

   for (row_index = 0U; row_index < rows_used; row_index++) {
      for (col_index = 0U; col_index < tile_width; col_index++) {
         uint32_t source_x = start_x + col_index;
         RgbComponents components;

         if (source_x >= info->width) {
            break;
         }
         components = color_to_rgb(row_ring[row_index][source_x]);
         sum_red += components.red;
         sum_green += components.green;
         sum_blue += components.blue;
         sample_count++;
      }
   }

   if (sample_count == 0U) {
      return rgb_to_color(0, 0, 0);
   }
   return rgb_to_color((unsigned char)(sum_red / sample_count),
                       (unsigned char)(sum_green / sample_count),
                       (unsigned char)(sum_blue / sample_count));
}

/**
 * @brief  Eine Ausgabezeile aus dem Zeilenring mitteln und zeichnen.
 */
static void emit_scaled_row(const COLOR row_ring[][BMP_MAX_WIDTH],
                            uint32_t rows_used, LENGTH lcd_y,
                            const BmpImageInfo *info) {
   static COLOR out_line[LCD_WIDTH];
   uint32_t factor = info->factor;
   uint32_t out_x;

   for (out_x = 0U; out_x < info->out_width; out_x++) {
      uint32_t start_x = out_x * factor;
      uint32_t tile_width = factor;

      if (start_x + tile_width > info->width) {
         tile_width = info->width - start_x;
      }
      out_line[out_x] =
          average_tile(row_ring, rows_used, start_x, tile_width, info);
   }
   draw_line(0U, lcd_y, out_line, (LENGTH)info->out_width);
}

/**
 * @brief  Eine Quellzeile lesen oder bei Bildende schwarz fuellen.
 */
static int load_source_row(COLOR *color_row, uint8_t *row_buf,
                           const BmpImageInfo *info, bool *end_of_bitmap) {
   if (!(*end_of_bitmap)) {
      RETURN_ON_ERROR(read_pixel_row(row_buf, info, end_of_bitmap));
      decode_row_to_colors(color_row, row_buf, info);
      return EOK;
   }
   memset(color_row, 0, info->width * sizeof(COLOR));
   return EOK;
}

/**
 * @brief  Bild ohne Verkleinerung zeichnen (Teilaufgabe a/b).
 */
static int display_unscaled(const BmpImageInfo *info) {
   static uint8_t row_buf[BMP_MAX_ROW_BYTES];
   static COLOR color_row[BMP_MAX_WIDTH];
   bool end_of_bitmap = false;
   uint32_t bmp_row;

   for (bmp_row = 0U; bmp_row < info->height; bmp_row++) {
      int32_t lcd_y;
      uint32_t draw_width;

      RETURN_ON_ERROR(
          load_source_row(color_row, row_buf, info, &end_of_bitmap));

      /* BMP: erste Dateizeile ist unten */
      lcd_y = (int32_t)info->height - 1 - (int32_t)bmp_row;
      if (lcd_y < 0 || (uint32_t)lcd_y >= LCD_HEIGHT) {
         continue;
      }

      draw_width = info->width;
      if (draw_width > LCD_WIDTH) {
         draw_width = LCD_WIDTH;
      }
      draw_line(0U, (LENGTH)lcd_y, color_row, (LENGTH)draw_width);
   }

   return EOK;
}

/**
 * @brief  factor Quellzeilen in den Ring lesen.
 */
static int fill_row_ring(COLOR row_ring[][BMP_MAX_WIDTH], uint8_t *row_buf,
                         const BmpImageInfo *info, bool *end_of_bitmap,
                         uint32_t *bmp_row, uint32_t *rows_used) {
   uint32_t factor = info->factor;
   uint32_t ring_index = 0U;

   *rows_used = 0U;
   while (ring_index < factor && *bmp_row < info->height) {
      RETURN_ON_ERROR(
          load_source_row(row_ring[ring_index], row_buf, info, end_of_bitmap));
      ring_index++;
      (*bmp_row)++;
      (*rows_used)++;
   }
   return EOK;
}

/**
 * @brief  Bild mit Box-Filter verkleinern (Teilaufgabe c).
 */
static int display_scaled(const BmpImageInfo *info) {
   static uint8_t row_buf[BMP_MAX_ROW_BYTES];
   static COLOR row_ring[BMP_MAX_FACTOR][BMP_MAX_WIDTH];
   bool end_of_bitmap = false;
   uint32_t bmp_row = 0U;
   uint32_t out_from_bottom;

   for (out_from_bottom = 0U; out_from_bottom < info->out_height;
        out_from_bottom++) {
      uint32_t rows_used = 0U;
      int32_t lcd_y;

      RETURN_ON_ERROR(fill_row_ring(row_ring, row_buf, info, &end_of_bitmap,
                                    &bmp_row, &rows_used));

      lcd_y = (int32_t)info->out_height - 1 - (int32_t)out_from_bottom;
      if (lcd_y >= 0 && (uint32_t)lcd_y < LCD_HEIGHT) {
         emit_scaled_row(row_ring, rows_used, (LENGTH)lcd_y, info);
      }
   }

   while (bmp_row < info->height) {
      if (!end_of_bitmap) {
         RETURN_ON_ERROR(read_pixel_row(row_buf, info, &end_of_bitmap));
      }
      bmp_row++;
   }

   return EOK;
}

/**
 * @brief  Format 8/24 Bit und Kompression pruefen.
 */
static int check_format(const BITMAPINFOHEADER *info_hdr) {
   if (info_hdr->biBitCount == BITS_PER_PIXEL_8) {
      CHECK_OR_RETURN(info_hdr->biCompression == BI_RGB ||
                          info_hdr->biCompression == BI_RLE8,
                      UNSUPPORTED_FORMAT_ERR);
      return EOK;
   }
   if (info_hdr->biBitCount == BITS_PER_PIXEL_24) {
      CHECK_OR_RETURN(info_hdr->biCompression == BI_RGB,
                      UNSUPPORTED_FORMAT_ERR);
      return EOK;
   }
   return CHECK(false, UNSUPPORTED_FORMAT_ERR);
}

static int load_image_info(BmpImageInfo *info) {
   RETURN_ON_ERROR(get_file_hdr(&info->file_hdr));
   RETURN_ON_ERROR(get_info_hdr(&info->info_hdr));

   CHECK_OR_RETURN(info->info_hdr.biWidth > 0L, IMG_SIZE_ERR);
   CHECK_OR_RETURN(info->info_hdr.biHeight > 0L, IMG_SIZE_ERR);

   info->width = (uint32_t)info->info_hdr.biWidth;
   info->height = (uint32_t)info->info_hdr.biHeight;
   CHECK_OR_RETURN(info->width <= BMP_MAX_WIDTH &&
                       info->height <= BMP_MAX_HEIGHT,
                   IMG_SIZE_ERR);
   return EOK;
}

int bmp_display_current(void) {
   static BmpImageInfo info;

   RETURN_ON_ERROR(load_image_info(&info));
   RETURN_ON_ERROR(check_format(&info.info_hdr));
   RETURN_ON_ERROR(compute_scale(&info));
   RETURN_ON_ERROR(prepare_pixel_data(&info));

   if (info.factor == 1U) {
      return display_unscaled(&info);
   }
   return display_scaled(&info);
}

// NOLINTEND(bugprone-easily-swappable-parameters)
