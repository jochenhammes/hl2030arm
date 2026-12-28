# Installationsanleitung

Treiber für den Brother HL-2030 auf Macs mit Apple Silicon.

## Das brauchst du

- Mac mit Apple Silicon, macOS 11 oder neuer
- Brother HL-2030, per USB-Kabel direkt am Mac
- Ein Konto mit Administratorrechten

## 1. Paket herunterladen

Unter [Releases](https://github.com/jochenhammes/hl2030arm/releases/latest)
**`InstallSisterDrivers.pkg`** laden. Die beiden anderen Dateien brauchst du nur
zum Deinstallieren.

## 2. Brothers Treiber entfernen (nur falls installiert)

Ist Brothers eigener Treiber auf dem Mac, verweigert sich der Installer. Dann
zuerst `UninstallBrotherDrivers.pkg` ausführen.

> **Achtung:** Das löscht den ganzen Ordner `/Library/Printers/Brother` und alle
> PPD-Dateien, deren Name mit `Brother` beginnt, also auch die Treiber
> **anderer** Brother-Geräte an diesem Mac.

## 3. Drucker anschließen

Drucker per USB mit dem Mac verbinden und **einschalten**.

## 4. Installieren

1. `InstallSisterDrivers.pkg` doppelklicken. Das Paket ist nicht mit einer Apple
   Developer ID signiert, macOS blockiert es deshalb beim ersten Versuch. Die
   Meldung mit **Fertig** schließen.
2. **Systemeinstellungen → Datenschutz & Sicherheit** öffnen, nach unten
   scrollen und bei `InstallSisterDrivers.pkg` auf **Dennoch öffnen** klicken.
3. Dem Installer folgen und das Admin-Passwort eingeben.

Lieber im Terminal? Dann entfällt der Umweg über die Systemeinstellungen:

```sh
sudo installer -pkg ~/Downloads/InstallSisterDrivers.pkg -target /
```

## 5. Prüfen

Unter **Systemeinstellungen → Drucker & Scanner** steht jetzt
**Brother HL-2030 series**. Drucke eine beliebige Seite. Soll er der
Standarddrucker sein, stellst du das auf derselben Seite ein.

## Umstieg von Version 0.1

Einfach Version 0.2 darüber installieren, **nicht** vorher deinstallieren. Der
Installer

- übernimmt deine Einstellungen (die Deckungswerte auf 5 % gerundet),
- entfernt den Hintergrunddienst und damit die Webseite auf
  `localhost:8631`,
- behält die Warteschlange `Brother HL-2030 series`.

## Einstellungen ändern

**Systemeinstellungen → Drucker & Scanner → Brother HL-2030 series →
Optionen & Füllstände → Optionen**

| Einstellung | Ab Werk | Wirkung |
|---|---|---|
| Rasterstil | Sunflower | Wie Grautöne und Fotos gerastert werden |
| Zellen-, Punkt-, Matrixgröße, Punktabstand | je Stil empfohlen | Wirkt nur beim passenden Rasterstil |
| Toner sparen bei Entwurf | Ein | Heller, weniger Toner |
| Toner sparen bei Normal | Ein | Heller, weniger Toner |
| Toner sparen bei Fein | Aus | |
| Deckung für Mittelgrau | 50 % | Höher macht Grautöne dunkler |
| Deckung für Schwarz | 100 % | Niedriger macht Schwarz heller |

Ist dir der Ausdruck zu blass, schalte zuerst **Toner sparen** aus.

Qualität (**Entwurf**, **Normal**, **Fein**), Papierformat, Medientyp und
Papierzufuhr wählst du im Druckdialog. Umschläge und dickes Papier gehören in
den **manuellen Einzug**.

## Wenn etwas nicht klappt

**Der Installer bricht ab: „no HL-2030 found“.** Drucker einschalten,
USB-Kabel prüfen und den Installer noch einmal ausführen.

**Der Installer meldet Brothers Treiber.** Schritt 2 ausführen.

**Die Installation scheitert aus anderem Grund.** Das Protokoll steht in
`/tmp/sisterhl2030-install.log`.

**Es wird nichts gedruckt.** Status des Druckers abfragen, während kein Auftrag
läuft:

```sh
/Library/Printers/SisterHL2030/sister-status
```

Für ein ausführliches Protokoll erst diesen Befehl ausführen, dann noch einmal
drucken:

```sh
cupsctl --debug-logging
```

Danach steht alles in `/var/log/cups/error_log`. Wieder abschalten:

```sh
cupsctl --no-debug-logging
```

**Die Füllstände ändern sich nicht.** Sie werden nur beim Drucken abgefragt.
Folgt ein Auftrag direkt auf den vorigen, antwortet der Drucker zu spät, und
der letzte Wert bleibt stehen.

## Deinstallieren

`UninstallSisterDrivers.pkg` von derselben
[Release-Seite](https://github.com/jochenhammes/hl2030arm/releases/latest)
laden und wie oben öffnen. Es entfernt Treiber und Warteschlange.
