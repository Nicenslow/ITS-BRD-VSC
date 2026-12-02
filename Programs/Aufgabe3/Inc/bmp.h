/**
 * @file bmp.h
 * @author Daniel Biedermann, HAW Hamburg
 * @date Dezember 2026
 * @brief BMP nach den Headern dekodieren und auf dem LCD anzeigen.
 */

#ifndef AUFGABE3_BMP_H
#define AUFGABE3_BMP_H

/**
 * @brief  Liest Palette und Pixel der aktuellen Datei und zeigt das Bild.
 *
 *         Voraussetzung: read_hdrs() war erfolgreich. Die Header kommen
 *         ueber get_file_hdr() / get_info_hdr(). Der Lesestrom steht direkt
 *         hinter BITMAPFILEHEADER und BITMAPINFOHEADER.
 *
 * @retval EOK bei Erfolg, sonst Fehlercode aus errorhandler.h
 */
int bmp_display_current(void);

#endif /* AUFGABE3_BMP_H */
