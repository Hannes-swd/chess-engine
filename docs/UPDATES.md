# Updates

Die App fragt beim Start GitHub nach dem neuesten Release von `Hannes-swd/chess-engine`
(`/releases/latest`). Hat der Release eine höhere Versionsnummer als die App, erscheint oben rechts
ein Hinweis mit den Neuerungen.

- **PC:** „Jetzt aktualisieren“ lädt das Windows-ZIP, schließt die App, ersetzt die Programmdateien
  und startet die neue Version. Partien, Einstellungen und eigene Mods (Dokumente\ChessEngine) und
  der Ordner `engines` (Stockfish) bleiben erhalten. Liegt das Programm in einem schreibgeschützten
  Ordner (z. B. „Programme“), öffnet sich stattdessen die Release-Seite.
- **Android:** „Jetzt aktualisieren“ lädt die APK in der App, prüft sie (dieselbe App, höhere Version)
  und öffnet den Installer. Du tippst nur noch auf „Installieren“ – ganz ohne Nachfrage geht es auf
  Android nicht (das erlaubt Android keiner App). Beim ersten Update fragt Android einmal, ob
  ChessEngine Apps installieren darf; danach geht es von selbst weiter.
- „Überspringen“ schlägt diese Version nicht mehr vor. In den Einstellungen unter **Updates**:
  Prüfung beim Start an/aus und „Jetzt nach Updates suchen“.

Es werden keine Daten über dich gesendet – nur eine Abfrage an die öffentliche GitHub-API.

## Einen Release veröffentlichen

1. Neue Versionsnummer in die Datei `VERSION` schreiben (z. B. `1.1.0`). PC und Android lesen sie
   beide; der Android-`versionCode` wird daraus berechnet (1.1.0 → 10100).
2. `tools\make_release.ps1` ausführen. Es baut, testet und legt in `dist\` ab:
   `ChessEngine-1.1.0-win64.zip` und `ChessEngine-1.1.0-android.apk`.
3. Committen und einen Tag pushen: `git tag v1.1.0` und `git push origin v1.1.0`.
   Der Ablauf `.github/workflows/release.yml` prüft, dass Tag und `VERSION` passen, baut das
   Windows-ZIP und legt den Release an.
4. Die APK aus `dist\` von Hand an den Release hängen (auf GitHub: Release bearbeiten → Datei
   hineinziehen). **Wichtig:** Android installiert ein Update nur, wenn die APK mit demselben Schlüssel
   signiert ist wie die installierte App – deshalb die APK immer am eigenen PC bauen, nicht auf GitHub.

Dateinamen: Das Windows-Paket muss auf `.zip` enden und `win` im Namen haben, die Android-Datei auf
`.apk`. Den Text des Releases zeigt die App als „Neu“-Liste (einfaches Markdown: `#`, `-`, `**`).
