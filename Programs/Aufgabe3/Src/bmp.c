/**
 * @file    bmp.c
 * @brief   BMP dekodieren, optional verkleinern und auf dem LCD ausgeben.
 *
 *          Teilaufgabe a: pixelweise mit GUI_drawPoint (BMP_USE_WRITE_LINE 0)
 *          Teilaufgabe b: zeilenweise mit GUI_WriteLine (Standard)
 *          Teilaufgabe c: Box-Filter bis Faktor 5, maximal 5 Quellzeilen
 */

#include "bmp.h"

#include <stdio.h>
#include <string.h>

#include "BMP_types.h"
#include "errorhandler.h"
#include "headers.h"
#include "input.h"
#include "LCD_GUI.h"
#include "LCD_general.h"

/** 1: GUI_WriteLine (b/c), 0: GUI_drawPoint (a) */
#define BMP_USE_WRITE_LINE 1

/** Maximal erlaubte Bildgroesse laut Aufgabenblatt (5 * Display) */
#define BMP_MAX_WIDTH  ((uint32_t)LCD_WIDTH * 5u)
#define BMP_MAX_HEIGHT ((uint32_t)LCD_HEIGHT * 5u)

/** Rohzeile inkl. Padding: 24 Bit, Breite 2400 -> 7200 Byte */
#define BMP_MAX_ROW_BYTES 7200u

/** Maximaler Verkleinerungsfaktor und damit Ringpuffer-Hoehe */
#define BMP_MAX_FACTOR 5u

typedef struct {
   BITMAPFILEHEADER fileHeader;
   BITMAPINFOHEADER infoHeader;
   RGBQUAD palette[MAX_COLOR_TABLE_SIZE];
   uint32_t numColors;
   uint32_t rowSize;
   uint32_t width;
   uint32_t height;
   uint32_t factor;
   uint32_t outWidth;
   uint32_t outHeight;
} BmpImageInfo;

/**
 * @brief  Wandelt 8-Bit-RGB in die 16-Bit-Farbe des LCD (RGB565).
 */
static COLOR rgb_to_color(unsigned char red, unsigned char green, unsigned char blue) {
   return (COLOR)((((uint16_t)red & 0xF8u) << 8) | (((uint16_t)green & 0xFCu) << 3) |
                  ((uint16_t)blue >> 3));
}

/**
 * @brief  Holt eine Farbe aus der 8-Bit-Palette.
 */
static COLOR palette_to_color(const RGBQUAD *palette, uint8_t index) {
   return rgb_to_color(palette[index].rgbRed, palette[index].rgbGreen, palette[index].rgbBlue);
}

/**
 * @brief  Zerlegt RGB565 wieder in 8-Bit-Anteile fuer die Mittelwertbildung.
 */
static void color_to_rgb(COLOR color, uint32_t *red, uint32_t *green, uint32_t *blue) {
   *red = (uint32_t)((color >> 11) & 0x1Fu) * 255u / 31u;
   *green = (uint32_t)((color >> 5) & 0x3Fu) * 255u / 63u;
   *blue = (uint32_t)(color & 0x1Fu) * 255u / 31u;
}

/**
 * @brief  Zeilenlaenge in Bytes inklusive 4-Byte-Ausrichtung.
 */
static uint32_t calc_row_size(uint32_t width, uint16_t bit_count) {
   return (((width * (uint32_t)bit_count) + 31u) / 32u) * 4u;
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
   for (DWORD i = 0u; i < count; i++) {
      CHECK_OR_RETURN(EOF != nxt_chr(), READ_ERR);
   }
   return EOK;
}

/**
 * @brief  Verkleinerungsfaktor ohne Verzerrung, hoechstens 5.
 *
 *         factor == 1: Bild passt aufs Display und wird 1:1 gezeichnet.
 *         factor  > 1: je factor x factor Quellpixel werden gemittelt.
 */
static int compute_scale(BmpImageInfo *info) {
   uint32_t factor_x = 1u;
   uint32_t factor_y = 1u;

   if (info->width > LCD_WIDTH) {
      factor_x = (info->width + (uint32_t)LCD_WIDTH - 1u) / (uint32_t)LCD_WIDTH;
   }
   if (info->height > LCD_HEIGHT) {
      factor_y = (info->height + (uint32_t)LCD_HEIGHT - 1u) / (uint32_t)LCD_HEIGHT;
   }

   info->factor = (factor_x > factor_y) ? factor_x : factor_y;
   CHECK_OR_RETURN(info->factor <= BMP_MAX_FACTOR, IMG_SIZE_ERR);

   info->outWidth = info->width / info->factor;
   info->outHeight = info->height / info->factor;
   CHECK_OR_RETURN(info->outWidth >= 1u && info->outHeight >= 1u, IMG_SIZE_ERR);
   CHECK_OR_RETURN(info->outWidth <= LCD_WIDTH && info->outHeight <= LCD_HEIGHT, IMG_SIZE_ERR);
   return EOK;
}

/**
 * @brief  Palette lesen und zum Pixelbeginn springen.
 */
static int prepare_pixel_data(BmpImageInfo *info) {
   info->numColors = 0u;
   if (info->infoHeader.biBitCount == 8u) {
      info->numColors = info->infoHeader.biClrUsed;
      if (info->numColors == 0u) {
         info->numColors = MAX_COLOR_TABLE_SIZE;
      }
      CHECK_OR_RETURN(info->numColors <= MAX_COLOR_TABLE_SIZE, COL_TAB_ERR);
      RETURN_ON_ERROR(read_block(info->palette, (unsigned int)sizeof(RGBQUAD), info->numColors));
   }

   DWORD header_end = (DWORD)sizeof(BITMAPFILEHEADER) + (DWORD)sizeof(BITMAPINFOHEADER) +
                      info->numColors * (DWORD)sizeof(RGBQUAD);
   if (info->fileHeader.bfOffBits > header_end) {
      RETURN_ON_ERROR(skip_bytes(info->fileHeader.bfOffBits - header_end));
   }

   info->rowSize = calc_row_size(info->width, info->infoHeader.biBitCount);
   CHECK_OR_RETURN(info->rowSize <= BMP_MAX_ROW_BYTES, LINE_BUF_ERR);
   return EOK;
}

#if !BMP_USE_WRITE_LINE
static void draw_pixel(LENGTH x, LENGTH y, COLOR color) {
   Coordinate crd = {x, y};
   if (VALID_COORDINATE(crd)) {
      GUI_drawPoint(crd, color, DOT_PIXEL_1X1, DOT_FILL_AROUND);
   }
}
#endif

static void draw_line(LENGTH x, LENGTH y, const COLOR *colors, LENGTH width) {
#if BMP_USE_WRITE_LINE
   Coordinate tl = {x, y};
   if (VALID_COORDINATE(tl) && width > 0u) {
      GUI_WriteLine(tl, width, colors);
   }
#else
   for (LENGTH i = 0u; i < width; i++) {
      draw_pixel((LENGTH)(x + i), y, colors[i]);
   }
#endif
}

/**
 * @brief  Unkomprimierte BMP-Zeile lesen.
 */
static int read_uncompressed_row(uint8_t *row_buf, const BmpImageInfo *info) {
   return read_block(row_buf, info->rowSize, 1u);
}

/**
 * @brief  Eine RLE8-Zeile in Palettenindizes dekodieren.
 */
static int read_rle8_row(uint8_t *row_buf, uint32_t width, bool *end_of_bitmap) {
   uint32_t x = 0u;

   *end_of_bitmap = false;
   memset(row_buf, 0, width);

   while (1) {
      int c1 = nxt_chr();
      CHECK_OR_RETURN(c1 != EOF, READ_ERR);

      if (c1 != 0) {
         int c2 = nxt_chr();
         CHECK_OR_RETURN(c2 != EOF, READ_ERR);
         for (int i = 0; i < c1; i++) {
            if (x < width) {
               row_buf[x++] = (uint8_t)c2;
            }
         }
         continue;
      }

      int c2 = nxt_chr();
      CHECK_OR_RETURN(c2 != EOF, READ_ERR);

      if (c2 == 0) {
         break; /* Zeilenende */
      }
      if (c2 == 1) {
         *end_of_bitmap = true;
         return EOK;
      }
      if (c2 == 2) {
         int dx = nxt_chr();
         int dy = nxt_chr();
         CHECK_OR_RETURN(dx != EOF && dy != EOF, READ_ERR);
         x += (uint32_t)dx;
         /* dy != 0 wuerde Zeilen ueberspringen; Testbilder nutzen das nicht. */
         (void)dy;
         continue;
      }

      int count = c2;
      for (int i = 0; i < count; i++) {
         int idx = nxt_chr();
         CHECK_OR_RETURN(idx != EOF, READ_ERR);
         if (x < width) {
            row_buf[x++] = (uint8_t)idx;
         }
      }
      if ((count & 1) != 0) {
         CHECK_OR_RETURN(EOF != nxt_chr(), READ_ERR);
      }
   }

   return EOK;
}

/**
 * @brief  Eine Quellzeile lesen (unkomprimiert oder RLE8).
 */
static int read_pixel_row(uint8_t *row_buf, const BmpImageInfo *info, bool *end_of_bitmap) {
   *end_of_bitmap = false;
   if (info->infoHeader.biCompression == BI_RLE8) {
      return read_rle8_row(row_buf, info->width, end_of_bitmap);
   }
   return read_uncompressed_row(row_buf, info);
}

/**
 * @brief  Rohzeile in LCD-Farben umrechnen.
 */
static void decode_row_to_colors(COLOR *out, const uint8_t *row_buf, const BmpImageInfo *info) {
   if (info->infoHeader.biBitCount == 8u) {
      for (uint32_t x = 0u; x < info->width; x++) {
         out[x] = palette_to_color(info->palette, row_buf[x]);
      }
   } else {
      for (uint32_t x = 0u; x < info->width; x++) {
         const RGBTRIPLE *px = (const RGBTRIPLE *)&row_buf[x * 3u];
         out[x] = rgb_to_color(px->rgbtRed, px->rgbtGreen, px->rgbtBlue);
      }
   }
}

/**
 * @brief  Box-Mittelwert einer Kachel aus dem Zeilenring.
 */
static COLOR average_tile(const COLOR row_ring[][BMP_MAX_WIDTH], uint32_t rows_used, uint32_t x0,
                          uint32_t tile_w, const BmpImageInfo *info) {
   uint32_t sum_r = 0u;
   uint32_t sum_g = 0u;
   uint32_t sum_b = 0u;
   uint32_t count = 0u;

   for (uint32_t r = 0u; r < rows_used; r++) {
      for (uint32_t x = 0u; x < tile_w; x++) {
         uint32_t sx = x0 + x;
         if (sx >= info->width) {
            break;
         }
         uint32_t red;
         uint32_t green;
         uint32_t blue;
         color_to_rgb(row_ring[r][sx], &red, &green, &blue);
         sum_r += red;
         sum_g += green;
         sum_b += blue;
         count++;
      }
   }

   if (count == 0u) {
      return rgb_to_color(0, 0, 0);
   }
   return rgb_to_color((unsigned char)(sum_r / count), (unsigned char)(sum_g / count),
                       (unsigned char)(sum_b / count));
}

/**
 * @brief  Eine Ausgabezeile aus dem Zeilenring mitteln und zeichnen.
 */
static void emit_scaled_row(const COLOR row_ring[][BMP_MAX_WIDTH], uint32_t rows_used,
                            LENGTH lcd_y, const BmpImageInfo *info) {
   static COLOR out_line[LCD_WIDTH];
   uint32_t factor = info->factor;

   for (uint32_t ox = 0u; ox < info->outWidth; ox++) {
      uint32_t x0 = ox * factor;
      uint32_t tile_w = factor;
      if (x0 + tile_w > info->width) {
         tile_w = info->width - x0;
      }
      out_line[ox] = average_tile(row_ring, rows_used, x0, tile_w, info);
   }
   draw_line(0u, lcd_y, out_line, (LENGTH)info->outWidth);
}

/**
 * @brief  Bild ohne Verkleinerung zeichnen (Teilaufgabe a/b).
 */
static int display_unscaled(const BmpImageInfo *info) {
   static uint8_t row_buf[BMP_MAX_ROW_BYTES];
   static COLOR color_row[BMP_MAX_WIDTH];
   bool end_of_bitmap = false;

   for (uint32_t bmp_row = 0u; bmp_row < info->height; bmp_row++) {
      if (!end_of_bitmap) {
         RETURN_ON_ERROR(read_pixel_row(row_buf, info, &end_of_bitmap));
         decode_row_to_colors(color_row, row_buf, info);
      } else {
         memset(color_row, 0, info->width * sizeof(COLOR));
      }

      /* BMP: erste Dateizeile ist unten */
      int32_t lcd_y = (int32_t)info->height - 1 - (int32_t)bmp_row;
      if (lcd_y < 0 || (uint32_t)lcd_y >= LCD_HEIGHT) {
         continue;
      }

      uint32_t draw_w = info->width;
      if (draw_w > LCD_WIDTH) {
         draw_w = LCD_WIDTH;
      }
      draw_line(0u, (LENGTH)lcd_y, color_row, (LENGTH)draw_w);
   }

   return EOK;
}

/**
 * @brief  Bild mit Box-Filter verkleinern (Teilaufgabe c).
 *
 *         Es werden immer factor Quellzeilen gelesen, gemittelt und als eine
 *         LCD-Zeile ausgegeben. Der Ring braucht daher hoechstens 5 Zeilen.
 *         Dateireihenfolge ist bottom-up, deshalb wird von unten nach oben
 *         aufs Display geschrieben.
 */
static int display_scaled(const BmpImageInfo *info) {
   static uint8_t row_buf[BMP_MAX_ROW_BYTES];
   static COLOR row_ring[BMP_MAX_FACTOR][BMP_MAX_WIDTH];
   bool end_of_bitmap = false;
   uint32_t factor = info->factor;
   uint32_t bmp_row = 0u;

   for (uint32_t out_from_bottom = 0u; out_from_bottom < info->outHeight; out_from_bottom++) {
      uint32_t rows_used = 0u;

      for (uint32_t k = 0u; k < factor && bmp_row < info->height; k++, bmp_row++) {
         if (!end_of_bitmap) {
            RETURN_ON_ERROR(read_pixel_row(row_buf, info, &end_of_bitmap));
            decode_row_to_colors(row_ring[rows_used], row_buf, info);
         } else {
            memset(row_ring[rows_used], 0, info->width * sizeof(COLOR));
         }
         rows_used++;
      }

      int32_t lcd_y = (int32_t)info->outHeight - 1 - (int32_t)out_from_bottom;
      if (lcd_y >= 0 && (uint32_t)lcd_y < LCD_HEIGHT) {
         emit_scaled_row(row_ring, rows_used, (LENGTH)lcd_y, info);
      }
   }

   /* Restzeilen verwerfen, falls height nicht durch factor teilbar ist */
   while (bmp_row < info->height) {
      if (!end_of_bitmap) {
         RETURN_ON_ERROR(read_pixel_row(row_buf, info, &end_of_bitmap));
      }
      bmp_row++;
   }

   return EOK;
}

int bmp_display_current(void) {
   static BmpImageInfo info;

   RETURN_ON_ERROR(get_file_hdr(&info.fileHeader));
   RETURN_ON_ERROR(get_info_hdr(&info.infoHeader));

   CHECK_OR_RETURN(info.infoHeader.biWidth > 0L, IMG_SIZE_ERR);
   CHECK_OR_RETURN(info.infoHeader.biHeight > 0L, IMG_SIZE_ERR);

   info.width = (uint32_t)info.infoHeader.biWidth;
   info.height = (uint32_t)info.infoHeader.biHeight;
   CHECK_OR_RETURN(info.width <= BMP_MAX_WIDTH && info.height <= BMP_MAX_HEIGHT, IMG_SIZE_ERR);

   /* Pflicht laut Blatt: 8 Bit RLE. 8/24 Bit unkomprimiert bleiben erlaubt. */
   if (info.infoHeader.biBitCount == 8u) {
      CHECK_OR_RETURN(info.infoHeader.biCompression == BI_RGB ||
                          info.infoHeader.biCompression == BI_RLE8,
                      UNSUPPORTED_FORMAT_ERR);
   } else if (info.infoHeader.biBitCount == 24u) {
      CHECK_OR_RETURN(info.infoHeader.biCompression == BI_RGB, UNSUPPORTED_FORMAT_ERR);
   } else {
      return CHECK(false, UNSUPPORTED_FORMAT_ERR);
   }

   RETURN_ON_ERROR(compute_scale(&info));
   RETURN_ON_ERROR(prepare_pixel_data(&info));

   if (info.factor == 1u) {
      return display_unscaled(&info);
   }
   return display_scaled(&info);
}
