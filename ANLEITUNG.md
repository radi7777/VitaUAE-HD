# VitaUAE HD: Anleitung

[English](GUIDE.md) · [Zur Übersicht](README.md)

## 1. Was du brauchst

- Eine PS Vita mit HENkaku oder Ensō. In den HENkaku-Einstellungen muss
  „Enable Unsafe Homebrew“ an sein.
- [VitaShell](https://github.com/TheOfficialFloW/VitaShell) zum Installieren und Kopieren.
- **Kickstart-ROMs** aus deinem eigenen Amiga oder einem gekauften Paket. Sie sind urheberrechtlich geschützt
  und deshalb **nicht dabei**. Ohne Kickstart startet kein Spiel.
- Deine Spiele, als Diskette, WHDLoad-Archiv oder Festplatten-Image.

## 2. Installieren

1. Kopiere `VitaUAE-HD.vpk` auf die Vita: In VitaShell SELECT drücken und per USB oder FTP übertragen.
2. Drücke in VitaShell auf der Datei × und bestätige die Installation.
3. Starte VitaUAE HD einmal. Dabei werden alle Ordner angelegt.

Ein Update installierst du genauso darüber. Spiele, Spielstände und Einstellungen bleiben erhalten.

## 3. Was kommt wohin?

Alles liegt in **`ux0:data/uae4arm/`**:

```
ux0:data/uae4arm/
├── kickstarts/   Kickstart-ROMs
├── adf/          Disketten und CDs
├── whdload/      WHDLoad-Spiele
├── hdf/          Festplatten-Images
└── shared/       Dateien zum Austausch mit dem Amiga
```

| Was | Ordner | Dateitypen |
|---|---|---|
| Kickstart-ROMs | `kickstarts/` | `.rom`, `.bin` |
| Disketten | `adf/` | `.adf`, `.adz`, `.dms`, `.zip` |
| CDs | `adf/` | `.cue`, `.iso` |
| WHDLoad-Spiele | `whdload/` | `.lha`, `.zip` oder entpackte Ordner |
| Festplatten | `hdf/` | `.hdf`, `.vhd` |

Unterordner sind erlaubt, bis zu drei Ebenen tief. CDs und CD32-Spiele sind noch nicht getestet. Liegen deine Spiele schon woanders, musst du nichts verschieben: Öffne
„Optionen“ → „Dateien durchsuchen“ und nimm den Ordner mit □ in die Bibliothek auf.

## 4. Kickstarts

Diese zwei reichen für fast alles:

| Datei | Für |
|---|---|
| `kick13.rom` (Kickstart 1.3) | A500, also die meisten Diskettenspiele |
| `kick31.rom` (Kickstart 3.1 für den A1200) | A1200, AGA-Spiele, WHDLoad und Festplatten |

- Die Version liest der Emulator aus dem ROM selbst. Der Dateiname ist nur für dich.
- Hast du dieselbe Version für mehrere Modelle, schreib das Modell in den Namen, etwa `kick31_a4000.rom`.
- Die Datei muss genau 256 KB oder 512 KB groß sein. Verschlüsselte ROMs und gepackte Dateien
  werden nicht erkannt.

## 5. Spiele starten

### Disketten

1. Kopiere die Dateien nach `adf/`.
2. Wähle das Spiel auf der Seite „Disketten“ und starte es mit ×.

Mehrere Disketten werden zu einem Spiel zusammengefasst, wenn sie gleich heißen und durchnummeriert
sind und im selben Ordner liegen, etwa `Spiel (Disk 1 of 2).adf` und `Spiel (Disk 2 of 2).adf`. Diskette 2 liegt dann schon im zweiten
Laufwerk. Gewechselt wird im Pausenmenü (SELECT + START).

Diskettenspiele laufen auf einem A500. Steht `AGA` oder `A1200` im Dateinamen, nimmt der Emulator einen A1200.

**Spielstände:** Manche Spiele speichern auf Diskette. Das geht nur mit ungepackten `.adf`-Dateien und ändert
die Datei selbst, heb dir also eine Kopie auf. `.adz`, `.dms` und `.zip` sind schreibgeschützt.

### WHDLoad

1. Kopiere die `.lha`- oder `.zip`-Dateien nach `whdload/`, ohne sie zu entpacken.
2. Beim ersten Start wird WHDLoad selbst geladen. Dafür braucht die Vita einmal WLAN.

**Klappt der Download nicht?** Lade die zwei Dateien am Computer und kopiere sie nach `ux0:data/uae4arm/`.
VitaUAE HD installiert WHDLoad dann von dort, ganz ohne Internet:

- [`WHDLoad_usr.lha`](https://whdload.de/whdload/WHDLoad_usr.lha) von whdload.de
- [`skick346.lha`](https://aminet.net/util/boot/skick346.lha) von aminet.net

**Aktualisieren:** „Optionen“ → „WHDLoad“ lädt die neueste Version. Selbst kopierte Dateien haben Vorrang,
lösche sie also vorher.

Einige Spiele brauchen zusätzlich `kick13.rom`. Spielstände liegen in `ux0:data/uae4arm/WHDSaves/`.

### Festplatten und Workbench

- Ein Image, von dem der Amiga starten kann, kommt nach `hdf/` und erscheint auf der Seite „Festplatten“.
- Auf der Seite „Amiga“ stellst du dir einen eigenen Amiga zusammen und gibst ihm bis zu zwei Images als DH0: und DH1:
- **Beende solche Systeme immer über SELECT + START → „Zurück zur Bibliothek“.** Dann wird alles
  fertig geschrieben. Beim Schließen mit der PS-Taste können die letzten Sekunden fehlen.

### Dateien austauschen

Was in `shared/` liegt, sieht der Amiga als Laufwerk `VITA:`, zum Lesen und Schreiben. Das gilt für Amigas mit
Festplatte und für solche, die du ohne Spiel startest. Diskettenspiele bekommen das Laufwerk nur, wenn du es
in ihrem Profil einstellst.

## 6. Steuerung

| Taste | Im Spiel |
|---|---|
| Steuerkreuz, linker Stick | Joystick |
| × | Feuer |
| ○, △, □ | 2. Feuerknopf, Springen (hoch), Dauerfeuer |
| Rechter Stick, L, R | Maus und ihre Tasten |
| Touchscreen | Maus: wischen bewegt, tippen klickt, zwei Finger halten die rechte Taste |
| SELECT | Amiga-Tastatur ein und aus |
| SELECT + START | Pausenmenü: Diskette wechseln, Bildgröße, FPS-Anzeige, Neustart |

In der Bibliothek wechseln L und R die Seite. △ öffnet das Profil eines Spiels.

## 7. Einstellungen

- **Für alle Spiele:** Seite „Optionen“, auch die Sprache.
- **Für ein einzelnes Spiel:** △ in der Bibliothek, etwa Amiga-Modell, Disketten-Tempo, Bildgröße und Tasten.

## 8. Mehr Tempo: 500 MHz (freiwillig)

VitaUAE HD läuft mit 444 MHz, und für die meisten Spiele reicht das. Aufwendige AGA-Spiele und Demos
profitieren von 500 MHz. Dafür brauchst du das Plugin [PSVshell](https://github.com/Electry/PSVshell):

1. Installiere PSVshell nach seiner Anleitung und starte die Vita neu.
2. Starte ein Spiel in VitaUAE HD.
3. Drücke SELECT + Hoch, bis das große Menü erscheint.
4. Geh auf die CPU, schalte mit × auf manuell (blau) und stell mit → 500 MHz ein.
5. Geh auf „save profile“ und drücke ×. Das Profil gilt nur für VitaUAE HD.

Öffnet sich dabei die Amiga-Tastatur, schließt SELECT sie wieder.

500 MHz verbrauchen mehr Akku und erzeugen mehr Wärme. Das Übertakten geschieht auf eigene Gefahr.

## 9. Wenn etwas nicht klappt

| Problem | Lösung |
|---|---|
| „Kickstart fehlt“ | Passendes ROM nach `kickstarts/` kopieren, siehe Abschnitt 4 |
| Das Spiel taucht nicht auf | Ordner und Dateityp prüfen, siehe Abschnitt 3, danach VitaUAE HD neu starten |
| Spiel startet nicht oder zeigt Fehler | Im Profil (△) einen anderen Amiga wählen. A500-Spiele laufen oft nicht auf dem A1200 |
| Diskettenspiel hängt beim Laden | Disketten-Tempo auf „Original“ stellen |
| Zu langsam | FPS-Anzeige einschalten. Voll sind 50, bei NTSC 60. Dann Abschnitt 8 probieren |
| Tastatur schreibt falsche Zeichen | Unter „Optionen“ die Amiga-Tastatur auf Englisch stellen |
| WHDLoad wird nicht geladen | WLAN, Datum und Uhrzeit prüfen, sonst die Dateien selbst kopieren, siehe Abschnitt 5 |

Hilft das nicht, melde den Fehler auf GitHub unter „Issues“. Schreib dazu, welches Spiel und welchen
Amiga du benutzt hast und was passiert ist. Bitte **keine ROMs und keine Spiele** anhängen.

## 10. Sichern

Für eine Sicherung kopierst du `ux0:data/uae4arm/` auf den Computer. Darin sind auch die Einstellungen (`conf/`)
und die WHDLoad-Spielstände (`WHDSaves/`).
