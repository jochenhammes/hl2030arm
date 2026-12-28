# Brother HL-2030 für Apple-Silicon-Macs

Ein arm64-Druckertreiber für den Brother HL-2030 unter macOS, ohne Rosetta.
Er ist eine verschlankte Fassung von
[SisterHL2030](https://github.com/RuiNelson/SisterHL2030) von Rui Nelson
(Herkunft und Änderungen: [UPSTREAM.md](UPSTREAM.md)).

**Stand:** Die CI baut das Paket auf einem Apple-Silicon-Mac (macOS 26),
installiert es, druckt über die macOS-Warteschlange in A4 und Letter und in
allen drei Qualitäten gegen einen Ersatzdrucker und deinstalliert es wieder.
Die Liste unter [Testen](#testen) ist am echten HL-2030 noch nicht abgehakt.

## Voraussetzungen

- Mac mit Apple Silicon, macOS 11 oder neuer
- Brother HL-2030 per USB direkt am Mac

## Herunterladen

Unter [Releases](https://github.com/jochenhammes/hl2030arm/releases) die
drei `.pkg`-Dateien der neuesten Version laden.

Ist dort noch nichts veröffentlicht: unter **Actions** den neuesten
erfolgreichen Lauf **build** öffnen und das Artifact `hl2030-arm64-pkg` laden
(GitHub-Anmeldung nötig).

## Installieren

1. **Nur falls Brothers eigener Treiber installiert ist:**
   `UninstallBrotherDrivers.pkg` ausführen. Der Installer verweigert sich sonst.

   > **Achtung:** Das löscht den ganzen Ordner `/Library/Printers/Brother` und
   > alle PPD-Dateien, deren Name mit `Brother` beginnt, also auch die Treiber
   > **anderer** Brother-Geräte an diesem Mac.

2. Drucker per USB anschließen und **einschalten**. Findet der Installer
   keinen Drucker, bricht er mit einem Fehler ab. Dann einfach mit
   angeschlossenem Drucker noch einmal ausführen.
3. `InstallSisterDrivers.pkg` öffnen. Das Paket ist nicht mit einer Apple
   Developer ID signiert, macOS blockiert es deshalb beim ersten Versuch. Dann
   unter **Systemeinstellungen → Datenschutz & Sicherheit** auf **Dennoch
   öffnen** klicken.

Danach gibt es den Drucker **Brother HL-2030 series**. Ob er der
Standarddrucker ist, stellst du unter Systemeinstellungen → Drucker & Scanner
ein. Ist eine frühere Version installiert, übernimmt der Installer ihre
Einstellungen und entfernt ihren Hintergrunddienst.

## Einstellungen

Unter **Systemeinstellungen → Drucker & Scanner → Brother HL-2030 series →
Optionen & Füllstände → Optionen**. Sie gelten für jeden Auftrag an diesen
Drucker:

- **Rasterstil** für Graustufen und Fotos und je Stil seine Punktgröße
- **Toner sparen** getrennt für Entwurf, Normal und Fein (ab Werk für Entwurf
  und Normal an)
- **Deckung für Mittelgrau** (Standard 50 %) und **Deckung für Schwarz**
  (Standard 100 %). Mehr beim Mittelgrau macht Grautöne dunkler. Für
  kräftigeres Schwarz das Toner sparen ausschalten.

Im Druckdialog: Qualität **Draft** (300 dpi), **Normal** (600 dpi) und **Fine**
(1200×600 dpi), Papier, Medientyp und Zufuhr.

Es läuft **kein Hintergrunddienst** und es gibt keine Webseite: macOS startet
den Filter des Treibers nur, während ein Auftrag läuft. Die Füllstände werden
deshalb nur beim Drucken aktualisiert. AirPrint für andere Geräte gibt es
nicht.

Der Treiber ist ein klassischer CUPS-Treiber (PPD und Filter). CUPS führt diese
Art seit Jahren als veraltet; sollte eine spätere macOS-Version sie entfernen,
funktioniert er dort nicht mehr.

## Testen

Bitte nach der ersten Installation durchgehen:

- [ ] Testseite auf A4: Ränder vollständig, Größe 1:1, keine fehlenden Zeilen
- [ ] Mehrseitiges PDF und 2 Kopien
- [ ] Ein Foto in **Normal** und in **Fine**
- [ ] Manueller Einzug (dickes Papier oder Umschlag)
- [ ] Toner-/Trommelstand unter Drucker & Scanner → Füllstände
- [ ] Drucken nach einem Neustart und nach Aus-/Einstecken des USB-Kabels
- [ ] Deinstallieren und neu installieren

## Fehlersuche

- Installationsprotokoll: `/tmp/sisterhl2030-install.log`
- Protokoll der Aufträge: `/var/log/cups/error_log` (ausführlich nach
  `cupsctl --debug-logging`)
- Status des Druckers: `/Library/Printers/SisterHL2030/sister-status`

## Deinstallieren

`UninstallSisterDrivers.pkg` ausführen.

## Selbst bauen

Auf einem Apple-Silicon-Mac genügen die Xcode Command Line Tools:

```sh
bash Scripts/build_distribution_packages.sh   # Ergebnis in distrib/
```

Die Tests brauchen zusätzlich `cmake`:

```sh
cmake -S . -B build
```

```sh
cmake --build build && ctest --test-dir build
```

Das Druckerprotokoll ist in [docs/protocol.md](docs/protocol.md) beschrieben.

## Lizenz

GNU GPL v2 oder neuer, siehe [LICENSE](LICENSE).
