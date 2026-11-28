# Design-Plan

**Worum es geht:** ein Schach-Übungsraum für jemanden, der besser werden will. Hauptaufgabe: spielen,
dann verstehen, *warum* ein Zug gut oder schlecht war.

**Woher die Identität kommt:** aus Papier und Druck – Partieformular, Notizbuch, Buchumschlag.
Flache Flächen mit harten schwarzen Konturen statt Schatten, eckige Formen, Monospace-Schrift.

## Farben

| Name | Hell | Dunkel | Rolle |
|---|---|---|---|
| Papier | `#F7E5C9` / `#FDF0DC` | `#191714` / `#221F1B` | Hintergrund / Kästen |
| Tinte | `#1D1B18` | `#EADBC2` | Text und alle Konturen |
| Orange | `#FF7A30` | `#FF7A30` | Handlungen: Start-Knöpfe, gewählte Chips, aktiver Bereich |
| Gelb | `#F9D94B` | `#E9C53F` | Kopfbänder der Seiten, Auswahl in Listen, letzter Zug |
| Salbei | `#7A8A82` | `#7A8A82` | dunkle Felder (Standard-Brett) |

Zugbewertungen bekommen eigene, gut unterscheidbare Farben (Brillant türkis, Sehr gut blau,
Bester Zug grün, Ungenau gelb, Fehler orange, Patzer rot) – nur dort und in den Statistiken.

## Schrift

- **Consolas** (Monospace) für alles; **Consolas Bold** für Überschriften, Zahlen, Uhren und Knöpfe.
- **Georgia Bold** in Versalien nur für das Logo.
- Keine Texte unter 12,5 px; lange Beschriftungen brechen um, statt in Schalter zu laufen.

## Layout

```
┌────┬───────────────┬──────────── Top-Leiste ───────────────────────────┐
│ ≡  │ ♞ CHESSENGINE │ Status der Partie                Elo  Bilanz  ◐ ⛶│
├────┴─┬─────────────┴────────────────────────────────────────────────────┤
│ Nav  │ ███████████ gelbes Kopfband: Titel, Untertitel █████████████████ │
│      │  Kennzahlen  │  Grafiken  │  Listen/Karten        (ganze Seite)   │
└──────┴──────────────────────────────────────────────────────────────────┘
```

Das Brett erscheint nur, wo es gebraucht wird: **Spielen**, **Analyse**, **Plugins** (Vorschau) und
während einer **Trainingsaufgabe**. Dann gibt es rechts ein bündig anliegendes Panel, getrennt durch
eine Tinten-Linie. **Start, Bots, Partien, Statistik, Training (Übersicht) und Einstellungen** sind
ganze Seiten mit gelbem Kopfband und nutzen die Breite für Grafiken:

- Bots: Stärkeleiter (alle Bots und du auf einer Elo-Achse), Karten mit Stil-Messbalken, Editor rechts
- Partien: Kennzahlen, Aktivitätskalender, Tabelle mit Genauigkeitsbalken, Vorschau der Endstellung
- Statistik: Elo-Verlauf, Bilanz-Ring, Genauigkeit je Partie, Zugqualität, Gegner, Eröffnungen
- Training: Karteikasten als Säulen, häufigste Fehler, Aufgaben und Eröffnungen als Karten mit Mini-Brett
- Einstellungen: drei Spalten, rechts eine Live-Vorschau des Bretts

## Prinzipien

1. **Konturen statt Schatten:** jeder Kasten hat eine 1,5-px-Tinten-Linie, keine Rundung, keinen Schatten.
2. **Orange heißt „tu etwas“:** nur Start-Knöpfe, gewählte Filter und der aktive Bereich sind orange.
   Gelb markiert, wo du bist (Kopfband, gewählte Zeile).
3. **Kein leeres Brett:** Bereiche ohne Partie zeigen Inhalt statt eines Bretts, das nichts tut.
4. **Icons sitzen optisch mittig** (am tatsächlichen Glyphen gemessen, nicht an der Zeilenhöhe).
5. **Texte sagen, was passiert:** „Partie starten“, „Öffnen und analysieren“, Fehlererklärungen in
   klaren Sätzen.
