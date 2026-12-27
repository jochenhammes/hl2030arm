# Brother HL-2030 für Apple-Silicon-Macs

Ein arm64-Druckertreiber für den Brother HL-2030 unter macOS, ohne Rosetta.
Er ist eine verschlankte Fassung von
[SisterHL2030](https://github.com/RuiNelson/SisterHL2030) von Rui Nelson
(Herkunft und Änderungen: [UPSTREAM.md](UPSTREAM.md)).

**Stand:** Die CI baut, installiert und druckt ohne echten Drucker. An einem
echten HL-2030 ist diese Fassung noch nicht geprüft, siehe
[Testen](#testen).

## Voraussetzungen

- Mac mit Apple Silicon, macOS 11 oder neuer
- Brother HL-2030 per USB direkt am Mac

## Herunterladen

1. Auf GitHub unter **Actions** den neuesten erfolgreichen Lauf **build** öffnen.
2. Unter **Artifacts** `hl2030-arm64-pkg` herunterladen (GitHub-Anmeldung nötig)
   und entpacken.

GitHub löscht Artifacts nach einiger Zeit. Unter **Actions → build → Run
workflow** oder mit einem neuen Push entsteht ein neues.

## Installieren

1. **Nur falls Brothers eigener Treiber installiert ist:**
   `UninstallBrotherDrivers.pkg` ausführen. Der Installer verweigert sich sonst.

   > **Achtung:** Das löscht den ganzen Ordner `/Library/Printers/Brother` und
   > alle PPD-Dateien, deren Name mit `Brother` beginnt, also auch die Treiber
   > **anderer** Brother-Geräte an diesem Mac.

2. Drucker per USB anschließen und **einschalten**. Ohne gefundenen Drucker
   meldet der Installer einen Fehler.
3. `InstallSisterDrivers.pkg` öffnen. Das Paket ist nicht mit einer Apple
   Developer ID signiert, macOS blockiert es deshalb beim ersten Versuch. Dann
   unter **Systemeinstellungen → Datenschutz & Sicherheit** auf **Dennoch
   öffnen** klicken.

Danach gibt es den Drucker **Brother HL-2030 series**, und er ist als
Standarddrucker eingestellt.

## Einstellungen

- Im Druckdialog: Qualität **Draft** (300 dpi, Tonersparen), **Normal**
  (600 dpi, Tonersparen) und **Fine** (1200×600 dpi).
- Unter <http://localhost:8631/> beim Drucker **Printing Defaults**:
  Rasterstil für Graustufen und Fotos, Tonersparen je Qualität, Helligkeit.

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
