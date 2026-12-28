# Brother HL-2030 für Apple-Silicon-Macs

Ein arm64-Druckertreiber für den Brother HL-2030 unter macOS, ohne Rosetta.
Er ist eine verschlankte Fassung von
[SisterHL2030](https://github.com/RuiNelson/SisterHL2030) von Rui Nelson
(Herkunft und Änderungen: [UPSTREAM.md](UPSTREAM.md)).

**Stand:** Die CI baut das Paket auf einem Apple-Silicon-Mac (macOS 26), installiert es,
druckt über die macOS-Warteschlange in A4 und Letter und in allen drei
Qualitäten gegen einen Ersatzdrucker und deinstalliert es wieder. Am echten
HL-2030 funktioniert der Treiber nach einem ersten Test; ob dort jeder Punkt
der Liste unter [Testen](#testen) geprüft wurde, ist nicht festgehalten.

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
ein.

## Einstellungen

- Im Druckdialog: Qualität **Draft** (300 dpi, Tonersparen), **Normal**
  (600 dpi, Tonersparen) und **Fine** (1200×600 dpi).
- Unter <http://localhost:8631/> beim Drucker **Printing Defaults**:
  Rasterstil für Graustufen und Fotos, Tonersparen je Qualität und die
  Schwärzung. Die Werte sind in Zehntelprozent: **Ink mid point** (Standard
  500) macht Grautöne höher dunkler und niedriger heller, **Ink saturation
  point** (Standard 1000, mehr geht nicht) hellt bei kleineren Werten auch
  Schwarz auf. Für kräftigeres Schwarz das Tonersparen ausschalten; in Draft
  und Normal ist es ab Werk an.

Ein Hintergrunddienst übernimmt das Drucken. Er ist nur auf diesem Mac
erreichbar, nicht im Netzwerk. AirPrint für andere Geräte gibt es nicht.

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
- Protokoll des Dienstes: `/Library/Logs/SisterHL2030.log`
- Status des Druckers: `/Library/Printers/SisterHL2030/sister-status`

## Deinstallieren

`UninstallSisterDrivers.pkg` ausführen.

## Selbst bauen

Auf einem Apple-Silicon-Mac mit Xcode Command Line Tools, `cmake` und
`pkg-config`:

```sh
bash Scripts/build_distribution_packages.sh   # Ergebnis in distrib/
```

Das Druckerprotokoll ist in [docs/protocol.md](docs/protocol.md) beschrieben.

## Lizenz

GNU GPL v2 oder neuer, siehe [LICENSE](LICENSE).
