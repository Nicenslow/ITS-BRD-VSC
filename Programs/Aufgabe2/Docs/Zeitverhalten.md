# Zeitverhalten

Der Timer zählt 90-mal je Mikrosekunde. Ein Überlauf des 32-Bit-Registers liegt bei etwa 47 s. `timebase_now` addiert jede Differenz in einen 64-Bit-Zähler und wird in jedem Super-Loop aufgerufen. Steht der Drehgeber länger als 47 s, bleibt die Spanne zwischen zwei Wechseln trotzdem richtig.

Die LCD-Ausgabe ist der langsame Teil. Beschriftungen entstehen nur in `display_init`. Winkel und Geschwindigkeit liegen in einem Puffer und verlassen ihn mit einem Zeichen je Durchlauf. D20 geht unmittelbar vor `lcdPrintC` auf high und direkt danach auf low. Die Impulsbreite am Oszilloskop ist die Zeit für ein Zeichen.

Zum Vergleich mit einem ganzen Super-Loop ohne Zeichen: D20 im Labor probeweise am Anfang des Durchlaufs setzen und am Ende löschen. Diese Messung ist deutlich kürzer als ein Zeichen. Ein voller Zahlenstring ist etwa so lang wie die Zeichenzahl mal der Einzelimpuls.

Neue Zahlen werden frühestens alle 300 ms berechnet. Fehlt in diesem Fenster ein Phasenwechsel, wartet das Programm auf den nächsten Wechsel, höchstens aber 3 s. Bei 0,1 Grad/s liegt zwischen zwei Phasen genau 3 s, weil ein Schritt 0,3 Grad ist. Vorher 0 anzuzeigen wäre gröber als diese Grenze.

Die Geschwindigkeit selbst benutzt nicht die 300 ms, sondern die Zeitstempel der beiden Phasenzählerstände. Die liegen auf den Wechseln und nicht auf dem Zeitpunkt der LCD-Ausgabe.

## Messung am Oszilloskop

Die Aufgabe verlangt zwei gemessene Zeiten und ihren Vergleich. Gemessen wird an D20 (PE4) gegen Masse des ITS-Boards. Trigger auf die steigende Flanke. Die Impulsbreite ist die Zeit, in der der Pin high ist.

### Zeit eines Zeichens

Im abgegebenen Programm misst D20 genau ein Zeichen. `display_pump` setzt den Pin unmittelbar vor `lcdPrintC` und löscht ihn direkt danach. Impulse gibt es nur, während ein neuer Winkel oder eine neue Geschwindigkeit hinausläuft. Im Leerlauf bleibt D20 low. Drehgeber langsam drehen oder die 3 s ohne Phasenwechsel abwarten, dann die Impulsbreite ablesen.

Ein Zahlenfeld ist 15 Zeichen lang, Winkel und Geschwindigkeit sind zwei Felder. Eine komplette Aktualisierung sind damit 30 solche Impulse.

### Zeit eines Super-Loop-Durchlaufs

Dieselbe Sonde, zwei zusätzliche Ablesungen an derselben Impulsfolge. Sie beschreiben den Durchlauf, in dem ein Zeichen mit ausgegeben wird:

- Impulsbreite: Zeit von `lcdPrintC`.
- Abstand von steigender Flanke zu steigender Flanke: Dauer eines Super-Loop-Durchlaufs inklusive dieses Zeichens.
- Low-Phase dazwischen: der übrige Durchlauf ohne die Zeichenausgabe.

Zum Gegenprüfen den Messpin in `display_pump` kurz entfernen, in `main` D20 am Anfang des `while` setzen und am Ende löschen, die Impulsbreite ablesen und die Änderung danach wieder zurücknehmen. Sonst überlagert der Schleifenpuls den Zeichenpuls.

### Ergebnis

| Messung                       | Impulsbreite | Abgelesen an                        |
| ----------------------------- | ------------ | ----------------------------------- |
| ein Zeichen, `lcdPrintC`    |              | D20, normales Programm              |
| Super-Loop mit diesem Zeichen | 2,7ms        | Abstand zweier steigender Flanken   |
| Super-Loop ohne Zeichen       |              | Low-Phase oder die kurze Gegenprobe |

Vergleich: ein Zeichen dauert ein Vielfaches eines Durchlaufs ohne Display. Eine volle Ausgabe in einem einzigen Durchlauf wäre etwa 30 Zeichenzeiten lang. Deshalb schreibt `display_pump` pro Super-Loop höchstens ein Zeichen. Die längste Schleife bleibt damit in der Größenordnung einer Zeichenausgabe, nicht einer ganzen Bildschirmzeile.
