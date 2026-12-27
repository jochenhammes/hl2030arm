# Herkunft

Der Treiber stammt aus [SisterHL2030](https://github.com/RuiNelson/SisterHL2030),
Version 2.1.0, Commit `fcbc4c82493bf4a3a776561316c5416f35d4c925`.
Copyright (C) 2026 Rui Nelson, GPL-2.0-or-later. Das Reverse Engineering des
Druckerprotokolls ([docs/protocol.md](docs/protocol.md),
[docs/reverse-engineering.md](docs/reverse-engineering.md)) ist die Arbeit
dieses Projekts. Die beiden Dokumente nennen auch Dateien, die hier nicht
enthalten sind.

Der erste Commit dieses Repos enthält die übernommenen Dateien unverändert
(`Scripts/_capture_listener.py` kam unverändert mit einem späteren Commit dazu),
so dass `git diff <erster Commit>` alle Änderungen zeigt.

## Nicht übernommen

Die Swift-App, der klassische CUPS-Filter, das Vorschauwerkzeug, die
x86_64-Bauskripte, die Entwickler-Installationsskripte, die Willkommenstexte
außer Deutsch und Englisch, Bilder und Screenshots.

## Geändert (2026-12-27)

- Der Dienst lauscht nur auf `localhost`
  (`launchd/com.ruinelson.sisterhl2030.printer.plist`).
- Gebaut und paketiert wird nur arm64, ohne App
  (`CMakeLists.txt`, `Scripts/build_distribution_packages.sh`,
  `distrib/distribution-install.xml.in`).
- Findet der Installer keinen Drucker, bricht er ab, statt eine Warteschlange
  ohne Qualitätsstufen anzulegen und Erfolg zu melden
  (`distrib/scripts-install/postinstall`, Willkommenstexte).
- Neu: CI (`.github/workflows/build.yml`, `Scripts/ci_install_test.sh`).

Encoder, Druckeranwendung und Statuswerkzeug sind unverändert. Namen und Pfade
(`SisterHL2030`, `com.ruinelson.*`) sind absichtlich geblieben, damit sich
Korrekturen aus dem Original leicht übernehmen lassen.

## Gegenprobe des Formats

Eine mit `sister-rawtobr` kodierte A4-Testseite wurde am 2026-12-27 mit
`brdecode` aus [brlaser](https://github.com/Owl-Maintain/brlaser), einem
unabhängig entstandenen Decoder, ohne abweichende Zeile zurückgewandelt.
