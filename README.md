# Brother HL-2030 für Apple-Silicon-Macs

Ein arm64-Druckertreiber für den Brother HL-2030 unter macOS, ohne Rosetta.
Er ist eine verschlankte Fassung von
[SisterHL2030](https://github.com/RuiNelson/SisterHL2030) von Rui Nelson
(Herkunft und Änderungen: [UPSTREAM.md](UPSTREAM.md)).

**Installieren:** siehe die [Installationsanleitung](INSTALL.md). Die Pakete
liegen unter [Releases](https://github.com/jochenhammes/hl2030arm/releases/latest).

**Stand (Version 0.2):** Am echten HL-2030 gedruckt und für gut befunden: A4 in
Entwurf, Normal und Fein, zwei Kopien, der manuelle Einzug und das Drucken
nach Aus- und Einstecken des USB-Kabels. Toner- und
Trommelstand kommen vom Drucker an. Noch offen ist die Liste unter
[Testen](#testen). Die CI baut die Pakete auf einem Apple-Silicon-Mac
(macOS 26) und ist dafür da, sie zu installieren, gegen einen Ersatzdrucker zu
drucken und sie zu deinstallieren; für Version 0.2 ist dieser Lauf noch nicht
durchgelaufen.

## Voraussetzungen

- Mac mit Apple Silicon, macOS 11 oder neuer
- Brother HL-2030 per USB direkt am Mac

## Installieren

Die [Installationsanleitung](INSTALL.md) führt Schritt für Schritt durch
Herunterladen, Installieren, den Umstieg von Version 0.1, Fehlersuche und
Deinstallieren. Kurz: Drucker per USB anschließen, `InstallSisterDrivers.pkg`
aus dem neuesten
[Release](https://github.com/jochenhammes/hl2030arm/releases/latest) öffnen und
unter **Systemeinstellungen → Datenschutz & Sicherheit** auf **Dennoch öffnen**
klicken.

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

Im Druckdialog: Qualität **Entwurf** (300 dpi), **Normal** (600 dpi) und
**Fein** (1200×600 dpi), Papier, Medientyp und Zufuhr.

Es läuft **kein Hintergrunddienst** und es gibt keine Webseite: macOS startet
den Filter des Treibers nur, während ein Auftrag läuft. Die Füllstände werden
deshalb nur beim Drucken aktualisiert. AirPrint für andere Geräte gibt es
nicht.

Der Treiber ist ein klassischer CUPS-Treiber (PPD und Filter). CUPS führt diese
Art seit Jahren als veraltet; sollte eine spätere macOS-Version sie entfernen,
funktioniert er dort nicht mehr.

## Testen

Am echten Drucker noch nicht geprüft:

- [ ] Mehrseitiges PDF
- [ ] Ein Foto in **Fein**
- [ ] Abbrechen eines Auftrags
- [ ] Drucken nach einem Neustart
- [ ] Deinstallieren und neu installieren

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
