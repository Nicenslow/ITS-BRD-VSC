# Aufgabe 3 – BMP-Anzeige

Empfängt `.bmp`-Dateien vom PC und zeigt sie auf dem LCD des ITS-Boards. Pflichtformat ist 8 Bit pro Pixel mit RLE8 und Farbpalette. Unkomprimierte 8- und 24-Bit-Bilder werden ebenfalls gezeichnet. Bilder bis 2400×1600 werden mit einem Box-Filter auf höchstens 480×320 verkleinert.

## Projekt öffnen

1. In VS Code das Workspace-Verzeichnis `ITS-BRD-VSC` öffnen.
2. Im CMSIS-View die Solution `Programs/Aufgabe3/Aufgabe3.csolution.yml` wählen.
3. `Refresh`, danach auf `vcpkg-configuration.json`: `Update Tool registry` und `Reactivate Environment`.
4. Bauen und mit `Load & Run` auf das Board laden.

## Bedienung

1. Am Board Transport wählen: **S7** = USB-CDC (zweites Kabel an CN13, Buchse neben Ethernet), **S6** = UART-via-USB (langsam).
2. Neue Python-GUI aus MS Teams starten und verbinden. Nur die aktuelle GUI spricht USB.
3. **S5** startet das erste Bild. Danach erscheint der Header, erneut **S5** zeigt das Bild, nochmals **S5** fordert die nächste Datei an.

## Module

| Modul | Herkunft | Aufgabe |
| --- | --- | --- |
| `input`, `headers`, `fileHeader`, USB-Stack | Starthilfe, unverändert | Transport, Header, Fehlercodes |
| `bmp` | eigene Lösung | Palette, RLE/RGB, Skalierung, LCD-Ausgabe |
| `main` | eigene Lösung | Init, Taster, Bildschleife |

Schalter in `bmp.c`: `BMP_USE_WRITE_LINE 1` nutzt `GUI_WriteLine` (Teilaufgabe b/c). Auf `0` stellen für pixelweise Ausgabe (Teilaufgabe a).

## Unterlagen

- `Docs/Modulkonzept.md`
- Aufgabenblatt und Starthilfe aus MS Teams
