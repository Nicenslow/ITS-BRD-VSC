# Modulkonzept

Ein Kasten ist ein C-Modul, also eine `*.h` und eine `*.c`. Das Modul gibt es einmal im Programm. `+` ist von anderen Modulen benutzbar, `-` nur innerhalb des Moduls. Oberhalb des Strichs stehen Typen und Variablen, unterhalb die Funktionen. Der Pfeil zeigt auf das benutzte Modul. Die Beschriftung nennt, was davon gebraucht wird. Kein Modul liest die mit `-` markierten Daten eines anderen Moduls.

`fileHeader`, `headers`, `input` und `errorhandler` kommen aus der BITMAP-Starthilfe und bleiben unverändert. `LCD_GUI` und `lcd` sind Module der Board-Bibliothek.

```mermaid
%%{init: {"theme": "base", "themeVariables": {"fontFamily": "Consolas, Courier New, monospace", "fontSize": "14px", "mainBkg": "#ffffff", "nodeBorder": "#222222", "lineColor": "#222222", "textColor": "#111111"}}}%%
classDiagram
direction TB

class main["&lt;File&gt; main"] {
    + int main(void)
}

class bmp["&lt;File&gt; bmp"] {
    - struct BmpImageInfo: Header, Palette, Breite, Hoehe, Faktor
    - COLOR row_ring[5][2400]
    - COLOR out_line[480]
    + int bmp_display_current(void)
    - COLOR rgb_to_color(red, green, blue)
    - int prepare_pixel_data(BmpImageInfo* info)
    - int read_rle8_row(row_buf, width, end_of_bitmap)
    - int display_unscaled(const BmpImageInfo* info)
    - int display_scaled(const BmpImageInfo* info)
}

class fileHeader["&lt;File&gt; fileHeader"] {
    + int input_file_header(void)
}

class headers["&lt;File&gt; headers"] {
    - BITMAPFILEHEADER file_hdr
    - BITMAPINFOHEADER info_hdr
    - bool hdrs_valid
    + int read_hdrs(void)
    + int get_file_hdr(BITMAPFILEHEADER* file_hdr_p)
    + int get_info_hdr(BITMAPINFOHEADER* info_hdr_p)
}

class input["&lt;File&gt; input"] {
    + transport_t ask_transport(void)
    + void init_input(transport_t transport)
    + void show_s5_hint(void)
    + void wait_for_s_i(int btn)
    + void open_nxt_file(void)
    + int nxt_chr(void)
    + int read_file(char* buf, unsigned int size, unsigned int count)
    + bool eof(void)
}

class errorhandler["&lt;File&gt; errorhandler"] {
    + EOK, READ_ERR, HEADER_ERR, UNSUPPORTED_FORMAT_ERR, IMG_SIZE_ERR
    + CHECK(cnd, err_no)
    + RETURN_ON_ERROR(fcall)
    + CHECK_OR_RETURN(cnd, err_no)
}

class LCD_GUI["&lt;File&gt; LCD_GUI"] {
    + void GUI_clear(COLOR color)
    + void GUI_drawPoint(Coordinate crd, COLOR color, DOT_PIXEL, DOT_STYLE)
    + void GUI_WriteLine(Coordinate tl, LENGTH width, const COLOR* colors)
}

class lcd["&lt;File&gt; lcd"] {
    + void lcdGotoXY(int x, int y)
    + void lcdPrintS(char* s)
}

main --> input : Transport und S5
main --> fileHeader : naechste Datei und Header
main --> bmp : Bild anzeigen
main --> errorhandler : EOK
bmp --> headers : get_file_hdr, get_info_hdr
bmp --> input : read_file, nxt_chr
bmp --> errorhandler : CHECK, RETURN_ON_ERROR
bmp --> LCD_GUI : GUI_WriteLine / GUI_drawPoint
fileHeader --> input : open_nxt_file, wait_for_s_i
fileHeader --> headers : read_hdrs, get_file_hdr, get_info_hdr
fileHeader --> errorhandler : RETURN_ON_ERROR
fileHeader --> LCD_GUI : GUI_clear
fileHeader --> lcd : Headertext
headers --> input : read_file
headers --> errorhandler : CHECK_OR_RETURN
```

## Verhalten

`main` stellt Board, 168-MHz-Takt und Transport ein. S7 wählt USB-CDC, S6 UART-via-USB. S5 startet jedes Bild. Nach dem Header zeigt `bmp` das Bild; erneut S5 fordert die nächste Datei an.

`input_file_header` öffnet die nächste Datei, lässt `headers` beide BMP-Header lesen und prüfen und gibt sie auf dem LCD aus. Danach steht der Lesestrom hinter den Headern.

`bmp_display_current` holt die geprüften Header, liest bei 8 Bit die Palette und springt zu `bfOffBits`. Unkomprimierte Zeilen kommen blockweise, RLE8 byteweise. RGB wird nach RGB565 gewandelt. Die erste Dateizeile liegt unten im Bild, deshalb wird die Y-Achse beim Zeichnen gespiegelt.

Passt das Bild auf 480×320, bleibt der Faktor 1 und die Ausgabe läuft zeilenweise mit `GUI_WriteLine`. Ist es größer, höchstens aber 2400×1600, bildet ein Box-Filter Kacheln bis 5×5 Pixel. Dafür liegen höchstens fünf Quellzeilen im Speicher. Andere Formate und zu große Bilder meldet `errorhandler` auf dem LCD.

## Schnitt

Die Übertragung und die Headerprüfung liegen in der Starthilfe. `bmp` kennt nur Bytes, geprüfte Header und die LCD-Zeichenfunktionen. `main` verbindet Taster, Dateiöffnung und Anzeige und hält keine Bilddaten.
