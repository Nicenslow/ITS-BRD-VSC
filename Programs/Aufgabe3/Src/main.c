/**
 * @file main.c
 * @author Daniel Biedermann, HAW Hamburg
 * @date Dezember 2026
 * @brief Aufgabe 3: BMP per USB empfangen und auf dem LCD anzeigen.
 *
 *        Ablauf:
 *          1. Transport waehlen (S7 = USB-CDC, S6 = UART-via-USB)
 *          2. Handshake mit der Python-GUI
 *          3. S5 startet jedes Bild
 *          4. Header pruefen, Bild dekodieren und ausgeben
 *          5. erneut S5 fuer das naechste Bild
 */

#include "LCD_GUI.h"
#include "LCD_Touch.h"
#include "bmp.h"
#include "error.h"
#include "errorhandler.h"
#include "fileHeader.h"
#include "fontsFLASH.h"
#include "init.h"
#include "input.h"
#include "usb_clock_config.h"
#include <timer.h>

/**
 * @brief  Programmstart und Bildschleife.
 * @retval 0 (wird bei Endlosschleife nicht erreicht)
 */
int main(void) {
   transport_t transport;

   initITSboard();
   switch_to_168_MHz();
   initTimer();
   GUI_init(DEFAULT_BRIGHTNESS);
   TP_Init(false);
   if (!checkVersionFlashFonts()) {
      Error_Handler();
   }

   transport = ask_transport();
   init_input(transport);

   show_s5_hint();
   wait_for_s_i(BUTTON_S5);

   while (1) {
      /*
       * input_file_header(): naechste Datei oeffnen, Header lesen/pruefen,
       * Header auf dem LCD zeigen, auf S5 warten und Display loeschen.
       * Danach steht der Lesestrom hinter den beiden Headern.
       */
      if (EOK != input_file_header()) {
         wait_for_s_i(BUTTON_S5);
         continue;
      }

      if (EOK != bmp_display_current()) {
         /* Fehlermeldung steht bereits auf dem LCD */
         wait_for_s_i(BUTTON_S5);
         continue;
      }

      /* Bild betrachten, dann naechste Datei anfordern */
      wait_for_s_i(BUTTON_S5);
   }
}
