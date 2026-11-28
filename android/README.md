# ChessEngine für Android

Dieselbe App wie am PC (C++, SDL2, Dear ImGui), mit eigenem Handy-Layout im Hochformat:
Navigation unten (Start, Spielen, Analyse, Training, Mehr), Brett oben, Inhalt darunter,
Scrollen durch Wischen, Zurück-Taste geht eine Ebene zurück.

## Installieren

`dist/ChessEngine-android.apk` aufs Handy kopieren (USB, Cloud, Mail) und antippen.
Android fragt einmal, ob die Datei-App „unbekannte Apps installieren“ darf – erlauben.
Läuft ab Android 11.

Partien, Profil und Einstellungen liegen auf dem Handy unter
`Android/data/de.chessengine.app/files/ChessEngine`.

## Bauen

Voraussetzungen: Android Studio bzw. Android-SDK mit NDK 28.2 und CMake 3.22.1, Java 17.

```powershell
cd android
.\gradlew.bat assembleDebug
```

Die APK liegt dann in `app/build/outputs/apk/debug/app-debug.apk`.
`local.properties` (Pfad zum SDK) legt Android Studio beim ersten Öffnen selbst an.

## Stockfish

Stockfish (GPL-3, ca. 100 MB) ist **nicht im Repository**. Für volle Stärke auf dem Handy:

1. Von <https://github.com/official-stockfish/Stockfish/releases> die Datei
   `stockfish-android-arm64-universal.tar.gz` laden und entpacken.
2. Die Datei `stockfish-android-arm64-universal` umbenennen in `libstockfish.so` und nach
   `android/app/src/main/jniLibs/arm64-v8a/` legen.

Android darf nur Programme aus dem Bibliotheksordner der App starten; deshalb der Name `lib….so`.
Ohne Stockfish spielen und analysieren die Bots mit der eingebauten, schwächeren Engine
(so auch im Emulator am PC, der x86_64 benutzt).

## Technisches

- `app/src/main/java/org/libsdl/app/` – Java-Teil von SDL 2.30.0 (zlib-Lizenz), unverändert.
- `ChessActivity` – startet `libmain.so` und gibt die Zurück-Geste an das Programm weiter.
- Bots, Plugins und Schriften kommen als Assets ins APK und werden beim ersten Start (und nach
  Updates) in den App-Ordner kopiert (`asset_index.txt` mit Prüfsumme).
- In `third_party/SDL2/src/sensor/android/SDL_androidsensor.c` ist `ALooper_pollAll` durch
  `ALooper_pollOnce` ersetzt (NDK 28 kennt die alte Funktion nicht mehr), wie in späteren SDL-Versionen.
- Am PC lässt sich das Handy-Layout mit `chessengine_gui.exe --phone` ausprobieren.
