#pragma once

#include "analysis/analysis.hpp"
#include "core/clock.hpp"
#include "core/game.hpp"
#include "core/pgn.hpp"
#include "engine/bot.hpp"
#include "engine/builtin_engine.hpp"
#include "engine/practice.hpp"
#include "engine/rating.hpp"
#include "engine/training.hpp"
#include "engine/uci_engine.hpp"
#include "net/lan.hpp"
#include "net/qr.hpp"
#include "net/update.hpp"
#include "ui/board_view.hpp"
#include "ui/image_cache.hpp"
#include "plugins/lua_plugin.hpp"
#include "ui/settings.hpp"
#include "ui/sound.hpp"
#include "ui/theme.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace chess::ui {

// Bereiche der linken Navigation
enum class Mode { Home, Play, Analysis, Training, Bots, Games, Stats, Plugins, Settings, Practice, Lan };

// Die komplette Oberflaeche:
//   oben    Top-Leiste (Logo, Status, Elo, Bilanz, Engine, Design)
//   links   Navigation (Spielen, Analyse, Bots, Partien, Einstellungen), einklappbar
//   Mitte   Brett mit Spielerleisten und Uhren
//   rechts  Panel zum gewaehlten Bereich (z. B. neue Partie / Zuege)
// Bot-Zuege und Analysen laufen in Hintergrund-Threads, damit nichts ruckelt.
class GuiApp {
public:
    // sandbox: Testmodus (Screenshots) – nichts auf die Platte schreiben, schon ab dem Start
    explicit GuiApp(Theme& theme, bool sandbox = false);
    ~GuiApp();
    GuiApp(const GuiApp&) = delete;
    GuiApp& operator=(const GuiApp&) = delete;

    void frame();

    // Fuer Screenshots/Tests: Zuege nachspielen (SAN, durch Leerzeichen getrennt) und optional analysieren.
    void demo(const std::string& moves, bool analyse);
    // "e2e4" = Pfeil, "d5" = Kreis; optional ein Feld auswaehlen und einen Tipp anfordern.
    void demoMarks(const std::string& marks, const std::string& select, bool hint);
    // 0 Spielen/Zuege, 1 Bots, 2 Analyse, 3 Partien, 4 Einstellungen, 5 Spielen/Neue Partie,
    // 6 Training/Aufgaben, 7 Statistik, 8 Plugins, 9 Training/Eroeffnungen, 10 Startseite
    void requestTab(int tab) {
        static const Mode modes[] = {Mode::Play,     Mode::Bots,  Mode::Analysis, Mode::Games,    Mode::Settings,
                                     Mode::Play,     Mode::Training, Mode::Stats, Mode::Plugins, Mode::Training,
                                     Mode::Home,     Mode::Lan,   Mode::Practice};
        if (tab < 0 || tab > 12) return;
        trainTab_ = tab == 9 ? 1 : 0;
        mode_ = modes[tab];
        playTab_ = tab == 5 ? 0 : 1;
    }
    void requestView(int ply) { setView(ply); }
    void requestBotGame(int profile, int timePreset = -1) {
        selectedProfile_ = profile;
        colorChoice_ = 0;
        if (timePreset >= 0) tcPreset_ = timePreset;
        startNewGame();
    }
    void requestEditorOpen() {
        mode_ = Mode::Bots;
        botEditOpen_ = true;
    }
    void requestNewBot() { createOwnBot(); }  // Tests: eigenen Bot anlegen (im Testmodus nicht gespeichert)
    void requestCollect() { openCollectDialog(); }  // Tests: Sammlungs-Dialog zeigen
    void requestUpdateCard() { requestUpdateDemo(); }  // Tests: Update-Hinweis zeigen
    void requestUpdateCheck() { startUpdateCheck(true); }  // Tests: echte Abfrage bei GitHub
    void requestUpdateFromZip(const std::string& zip) { upd_.zip = std::filesystem::path(reinterpret_cast<const char8_t*>(zip.c_str())); finishUpdate(); }  // Tests: Installation
    bool demoCollection_ = false;  // Tests: die ersten Partien als Sammlung zeigen (nur im Speicher)
    void requestDemoCollection() { demoCollection_ = true; }
    void requestHotseat() {  // Tests: ohne Bot (zu zweit an einem Geraet)
        selectedProfile_ = -1;
        startNewGame();
    }
    // Tests: 1 Selbstanalyse starten, 2 dazu Beispiel-Einschaetzungen, 3 danach aufdecken
    void requestSelf(int stage) {
        const int keepView = view_;
        startSelfAnalysis();
        if (stage >= 2)
            for (int p = 0; p < game_.ply(); ++p) {
                SelfMark& m = self_.marks[p];
                m.verdict = 1 + p % 3;
                if (m.verdict == 3) {
                    const auto legal = game_.positionAt(p).legalMoves();
                    if (!legal.empty()) m.better = legal.front();
                }
            }
        if (stage >= 3) revealSelfAnalysis();
        if (keepView >= 0) setView(keepView);
    }
    void requestOpen(const std::string& path) { openSavedGame(std::filesystem::path(path)); }
    void requestSidebar(bool expanded) { settings_.sidebarExpanded = expanded; }
    void requestPlugins(const std::vector<std::string>& ids) {  // fuer Screenshots: Plugins aktivieren
        settings_.plugins = ids;
        startNewGame();
    }
    void requestDrill(int opening) {  // fuer Screenshots: Aufgabe (-1) oder Eroeffnung starten
        mode_ = Mode::Training;
        if (opening < 0) {
            trainTab_ = 0;
            startPuzzle();
        } else {
            trainTab_ = 1;
            startOpeningDrill(static_cast<size_t>(opening));
        }
    }
    // Fuer Screenshots: 0 Uebersicht, 1 Rush, 2 Serie, 3 bewertet, 4 beruehmte Partie, 5 Koordinaten (laufend),
    // 6 Solo, 7 Editor, 8 Schachuhr (laufend), 9 Endspiel, 10 Koordinaten benennen
    void requestPractice(int what) {
        mode_ = Mode::Practice;
        practice_ = PracticeSession{};
        if (what >= 11 && what <= 16) practiceCat_ = what - 11;  // 11..16: Unterseite einer Kategorie
        switch (what) {
            case 1: startRush(PracticeKind::Rush, 0); break;
            case 2: startRush(PracticeKind::Streak, 0); break;
            case 3: startRush(PracticeKind::Rated, 0); break;
            case 4: startMasterGame(0); break;
            case 5: case 10:
                practice_.kind = PracticeKind::Coordinates;
                practice_.nameMode = what == 10;
                startCoordinates();
                break;
            case 6: practice_.kind = PracticeKind::Solo; startSolo(true); break;
            case 7: openEditor(game_.position()); break;
            case 8:
                practice_.kind = PracticeKind::Clock;
                resetChessClock();
                practice_.clockRunning = 1;
                practice_.clockLast = std::chrono::steady_clock::now();
                break;
            case 9: startEndgame(0); break;
            default: break;
        }
    }
    void requestBoardTheme(int i) { settings_.boardTheme = i, applyTheme(); }
    void requestPieceSet(int i) { settings_.pieceSet = i, applyTheme(); }
    void requestTexturePack(const std::string& id) { settings_.texturePack = id, applyTheme(); }  // Tests
    void requestLanguage(int i) { settings_.language = i, applyTheme(); }
    void requestScroll(float px) { pageScroll_ = px; }  // fuer Screenshots: ganze Seiten nach unten scrollen
    void requestPreview(int steps) { requestedPreview_ = steps; }  // nach der Analyse: bessere Variante zeigen
    // Testmodus (Screenshots): nichts auf die Platte schreiben – keine Partien, keine Elo, keine Einstellungen
    void setSandbox(bool on) { sandbox_ = on; }
    // Fuer Bilder (Plugin-Icons, Vorschaubilder): der SDL-Renderer des Fensters
    void setRenderer(SDL_Renderer* r) { images_.setRenderer(r); }
    // Fuer Screenshots: Design/Hilfen setzen, ohne die gespeicherten Einstellungen zu aendern
    void overrideTheme(bool dark) {
        settings_.darkTheme = dark;
        applyTheme();
    }
    void overrideAssists(int preset) {  // 0 Lernen, 1 Standard, 2 Ohne Hilfen
        const bool dark = settings_.darkTheme, sidebar = settings_.sidebarExpanded;
        settings_ = preset == 0 ? AssistSettings::learning() : preset == 2 ? AssistSettings::none()
                                                                           : AssistSettings::standard();
        settings_.darkTheme = dark;
        settings_.sidebarExpanded = sidebar;
    }
    // Fuer Tests: im WLAN sichtbar werden (Name optional) und sofort eine Browser-Einladung oeffnen
    void requestLan(const std::string& name, bool invite, bool guestWhite = false) {
        lanLoad();
        if (!name.empty()) {
            lanName_ = name;
            std::snprintf(lanNameBuf_, sizeof(lanNameBuf_), "%s", name.c_str());
        }
        lanEnsureStarted();
        lan_.setName(lanName_);
        mode_ = Mode::Lan;
        lanView_ = 1;
        if (invite && lan_.running())
            lanHostGame(net::LanService::randomCode(6), net::LanService::randomCode(16), "", guestWhite ? Color::White : Color::Black, "Gast", "",
                        TimeControl::minutes(5, 0), true);
    }
    std::string lanInviteUrl() const { return lan_.inviteUrl(); }
    void requestSecretAutoPick() { secretAutoPick_ = true; }  // Tests: eigene geheime Auswahl zufaellig
    // Fuer Tests: den Spieler mit diesem Namen herausfordern, sobald er auftaucht / Herausforderungen sofort annehmen
    void requestLanAuto(const std::string& challengeName, bool autoAccept) {
        lanAutoChallenge_ = challengeName;
        lanAutoAccept_ = autoAccept;
    }
    bool busy() const { return botThinking() || analysisRunning() || hintRunning(); }
    // Handy/Android: App geht in den Hintergrund -> laufende Partie und Einstellungen sichern
    void suspend() {
        saveResume();
        saveSettings();
    }
    // Zurueck-Taste (Android): eine Ebene zurueck; false = nichts mehr zurueck (App darf beendet werden)
    bool handleBack();
    // Schmales Hochformat (Handy): Navigation unten, Brett oben, Inhalt darunter
    bool narrow() const { return narrow_; }

private:
    // --- Spielablauf --------------------------------------------------------
    void startNewGame();
    void loadFen(const std::string& fen);
    void playMove(const Move& m);
    void undo();
    void setView(int ply);
    void pollJobs();
    void maybeStartBot();
    void startAnalysis();
    void startHint();
    std::optional<Move> currentHint() const;
    bool commitMove(const Move& m);  // Zug ausfuehren inkl. Uhr (Inkrement, Verlauf fuer Zuruecknehmen)
    void tickClock();
    void resign();
    TimeControl selectedTimeControl() const;
    void reloadProfiles();
    Engine& engineFor(EngineChoice choice);
    // Bot "denkt": Engine rechnet noch, oder der Zug wartet auf die menschliche Bedenkzeit
    bool botThinking() const { return botJob_.valid() || pendingBot_.has_value(); }
    bool analysisRunning() const { return analysisJob_.valid(); }
    bool hintRunning() const { return hintJob_.valid(); }
    bool engineBusy() const { return botJob_.valid() || analysisRunning() || hintRunning() || harvestRunning(); }
    bool harvestRunning() const { return harvestJob_.valid(); }

    // --- Zeichnen -------------------------------------------------------------
    void handleShortcuts();
    void drawBoardArea();
    void drawPlayerBar(Color side, ImVec2 min, ImVec2 max);
    void drawClock(Color side, ImVec2 min, ImVec2 max);
    void botEditor();
    void drawEvalBar(ImVec2 min, ImVec2 max);
    void drawResultCard(ImVec2 areaMin, ImVec2 areaMax);  // Ergebnis-Fenster ueber diesem Bereich
    // Rahmen (layout.cpp)
    void drawTopBar(float height);
    void drawNav(float width);
    void drawRightPanel();
    void panelHeader(const char* glyph, const char* title);
    void panelPlay();
    void playSetup();
    void playMoves();
    bool iconButton(const char* id, const char* glyph, const char* tooltip, bool active = false, float width = 0,
                    bool enabled = true);
    bool navItem(const char* glyph, const char* label, bool active, float width);
    // Bausteine fuer ein ruhiges, eigenes Erscheinungsbild (layout.cpp)
    void sectionTitle(const char* text);
    bool toggleRow(const char* label, bool* value, const char* help = nullptr, float indent = 0);
    bool timeChip(const char* id, const char* big, const char* small, bool selected, ImVec2 size);
    void drawBotAvatar(ImDrawList* dl, ImVec2 center, float radius, const BotProfile* profile) const;
    bool botRow(const char* id, const BotProfile* profile, bool selected, bool showDescription);
    std::string figurine(const std::string& san) const;
    bool iconTab(const char* glyph, const char* label, bool active, float width);
    // Analyse-Bericht (analysis_panel.cpp)
    void drawEvalGraph(float height);
    void drawCoachCard();                     // angezeigter Zug in Worten + Legende der Pfeile
    ImU32 coachArrowColor(int kind) const;    // 0 dein Zug, 1 besser, 2 Drohung danach
    void drawPreviewBanner(ImVec2 min, ImVec2 max);
    void startPreview(const Position& base, std::vector<Move> moves, std::string title);
    void setPreviewIndex(int index);
    // Wertung
    bool isRated() const;
    std::string unratedReason() const;
    void rateFinishedGame();
    // Panels mit bestehendem Inhalt
    void tabAnalysis();
    void tabExport();
    // Gespeicherte Partien (games_panel.cpp)
    void scanSavedGames();
    void openSavedGame(const std::filesystem::path& path);
    bool openPgn(const std::string& text, const std::filesystem::path& path);  // zum Nachspielen, nie gewertet
    void saveSettings();
    void applyTheme();
    bool card(const char* id, const std::string& title, const std::string& chip, const std::string& desc,
              bool selected);
    bool primaryButton(const char* label, ImVec2 size = ImVec2(0, 0));

    // --- Texturpakete (texture_packs.cpp): eigene Figuren- und Brettbilder, gelten ueberall ---------
    struct TexturePack {
        std::string id, name, nameEn, author, error;
        std::filesystem::path dir;
        std::map<std::string, std::string> white, black;  // Figuren-id -> Bilddatei
        std::optional<ImVec4> light, dark;                // Brettfarben
        std::string board;                                // Brettbild
    };
    std::vector<TexturePack> texturePacks_;
    void reloadTexturePacks();
    void applyTexturePack();
    bool texturePackPicker();  // Einstellungen > Aussehen

    // --- Modpacks (modpacks.cpp): mehrere Mods (+ Texturpaket) als Gruppe -----------------------------
    struct Modpack {
        std::string id, name, nameEn, description, descriptionEn, error, texture;
        std::filesystem::path dir;
        std::vector<std::string> mods;  // Reihenfolge = Rangfolge
    };
    std::vector<Modpack> modpacks_;
    char modpackNameBuf_[48] = {};
    std::string modpackDeleteConfirm_;
    void reloadModpacks();
    bool modpackActive(const Modpack& mp) const;
    void activateModpack(const Modpack& mp, bool startGame);
    float modpackSection(float x0, float W, float y);  // Mods-Seite; liefert die naechste freie Zeile

    // --- Updates (updater.cpp): neues GitHub-Release vorschlagen und installieren ---------------------
    int screenKeptOn_ = -1;         // Bildschirm bleibt waehrend einer Partie an (-1 = noch nicht gesetzt)
    bool swipeOnBoard_ = false;     // Handy: Wisch ueber das Brett blaettert durch die Zuege
    ImVec2 swipeLast_{};

    struct UpdateState {
        std::future<std::string> check;          // Antwort von GitHub (JSON), leer bei Fehler
        std::shared_ptr<std::string> checkError = std::make_shared<std::string>();
        bool checking = false, manual = false, started = false;
        std::optional<net::Release> latest;      // neuer als diese Version
        std::string status;                      // Zeile in den Einstellungen
        bool show = false;                       // Hinweis-Karte zeigen
        std::future<std::string> download;       // leer = fertig, sonst Fehlertext
        std::shared_ptr<std::atomic<long long>> done = std::make_shared<std::atomic<long long>>(0);
        std::shared_ptr<std::atomic<long long>> total = std::make_shared<std::atomic<long long>>(0);
        bool downloading = false;
        std::filesystem::path zip;
        bool waitPermission = false;   // Android: wartet auf "Unbekannte Apps installieren"
        bool installerOpened = false;  // Android: Installer ist offen, du tippst "Installieren"
        double permCheckAt = 0;
    } upd_;
    void startUpdateCheck(bool manual);
    void updateTick();
    void drawUpdateCard();
    void beginUpdate();             // Windows: ZIP laden und ersetzen; Android: APK im Browser
    void finishUpdate();            // Windows: Skript starten, App beenden
    void updateSettingsSection();
    void requestUpdateDemo();       // Tests: Karte mit einem erfundenen Release zeigen

    // --- Warum Remis? (draw_help.cpp) ---------------------------------------------------------------
    struct DrawInfo {
        std::string what, tip;  // Erklaerung in Alltagssprache, Tipp fuers naechste Mal
        int showView = -1;      // Ansicht, an der das Remis begann (-1 = keine)
    };
    DrawInfo drawInfo() const;
    void drawWarnings();        // nach jedem Zug: vor Wiederholung und 50-Zuege-Regel warnen
    void gameEndBar();          // Analyse-Panel: Ergebnis, Warum, Revanche/Neue Partie

    // --- Sammlungen (collections.cpp): gute Partien mit Namen in eine Sammlung legen ---------------
    // Gespeichert als PGN-Tags [Title "..."] und [Collection "..."] in der Partiedatei selbst.
    std::string gameTitle_, gameCollection_;
    bool collectRequest_ = false;      // Dialog im naechsten Frame oeffnen
    char collectTitle_[96] = {};
    char collectName_[64] = {};
    std::string gamesCollection_;      // Filter auf der Seite Partien ("" = alle)
    bool canCollect() const;
    void openCollectDialog();
    void drawCollectDialog();
    std::vector<std::pair<std::string, int>> collections() const;  // Name, Anzahl Partien
    float collectionChips(float x0, float W, float y);              // Partien-Seite: Filter-Chips

    // --- Selbstanalyse (self_analysis.cpp): erst selbst einschaetzen, dann mit Stockfish vergleichen ---
    struct SelfMark {
        int verdict = 0;               // 0 offen, 1 gut, 2 unsicher, 3 Fehler
        std::optional<Move> better;    // dein Vorschlag fuer einen besseren Zug
    };
    struct SelfAnalysis {
        bool active = false;           // Engine verborgen, du bewertest
        bool revealed = false;         // Vergleich mit Stockfish
        bool guessing = false;         // Brett zeigt die Stellung vor dem Zug: besseren Zug ziehen
        std::map<int, SelfMark> marks; // Halbzug-Index (0 = erster Zug) -> deine Einschaetzung
        std::optional<GameAnalysis> stash;  // verborgene Engine-Analyse
        int side = -1;                 // -1 beide Seiten, sonst 0 Weiss / 1 Schwarz
    } self_;
    bool selfAnalysisAvailable() const { return game_.ply() >= 2 && !gameInProgress(); }
    void startSelfAnalysis();
    void revealSelfAnalysis();
    void panelSelfAnalysis();          // rechtes Panel waehrend der Selbstanalyse
    void selfComparison();             // nach dem Aufdecken: oben im Analyse-Panel
    bool selfMovesOf(int ply) const;   // gehoert dieser Halbzug zur bewerteten Seite?
    int selfFocusPly() const;          // der Zug, den du gerade einschaetzt (-1 = keiner)
    void selfAnalysisButtons();        // Analyse-Panel: "Selbst analysieren" und "In Sammlung"

    // --- Plugins (plugins_panel.cpp) -----------------------------------------------
    void reloadPlugins();
    void applyPluginUi();  // ui.*-Aufrufe der Plugins ausfuehren (Meldung, Klang, Markierung)
    Variant currentVariant();  // Standardschach + aktive Plugins (fuer jede neue Partie neu gebaut)
    void panelPlugins();
    std::vector<plugins::PluginInfo> plugins_;
    std::vector<std::string> pluginErrors_;
    std::vector<std::shared_ptr<plugins::LuaPlugin>> gamePlugins_;  // Plugins der laufenden Partie (fuer das Log)
    bool pluginGame_ = false;  // laufende Partie nutzt Plugins -> ungewertet
    bool pluginPlayerStarts_ = false;  // ein aktives Plugin will, dass der Mensch den ersten Zug macht
    std::string pluginSel_;    // in der Plugin-Ansicht ausgewaehlt (Detailseite in der Mitte)
    struct PluginSummary {
        std::optional<Position> start;   // Startstellung des Plugins allein
        std::vector<std::string> facts;  // was es aendert, aus der gebauten Variante abgelesen
        std::string error;
    };
    std::map<std::string, PluginSummary> pluginSummaries_;
    const PluginSummary& pluginSummary(const plugins::PluginInfo& info);
    void drawPluginDetail();
    void drawPluginIcon(ImDrawList* dl, const plugins::PluginInfo& p, ImVec2 p0, float size);
    void drawMiniBoard(ImDrawList* dl, const Position& pos, ImVec2 p0, float size);
    ImageCache images_;

    // --- Spielgefuehl ----------------------------------------------------------------
    void playSounds(const Position& before, const Move& m);
    void playSound(Sound::Kind kind);
    void offerDraw();
    void saveResume();  // laufende Partie beim Beenden merken
    void loadResume();  // ... und beim naechsten Start anbieten
    void resumeGame();
    Sound sound_;
    bool soundReady_ = false;
    bool soundTried_ = false;
    std::optional<Score> lastBotScore_;  // Bewertung des letzten Bot-Zuges aus Sicht des Bots
    int endSoundGen_ = -1;
    int lastTickSecond_ = -1;
    std::optional<Move> premove_;
    int drawOfferPly_ = -100;
    std::string resumeText_;  // gespeicherte Partie (JSON), leer = nichts fortzusetzen
    std::string resumeInfo_;

    // --- Training (training_panel.cpp) --------------------------------------------------
    struct Drill {
        Position start{PieceRegistry::standard()};
        Position current{PieceRegistry::standard()};
        std::vector<Move> line;  // erwartete Zuege (Spieler und Gegner abwechselnd)
        Color user = Color::White;
        int index = 0;
        int mistakes = 0;
        bool done = false;
        bool revealed = false;
        std::string title, subtitle;
        int puzzle = -1;      // Index in training_.puzzles
        int opening = -1;     // Index in openings()
        double replyAt = 0;   // Gegnerzug automatisch ab diesem Zeitpunkt
        std::optional<Move> flash;
        bool flashGood = true;
        double flashUntil = 0;
        std::string feedback;
        int bank = -1;        // Aufgabe aus der eingebauten Sammlung (Ueben)
        int master = -1;      // beruehmte Partie zum Mitraten (Ueben)
        bool practice = false;  // gehoert zu einer Uebung (Puzzle Rush, Serie, Fehler nachspielen ...)
        bool strict = false;  // ein falscher Zug beendet die Aufgabe (Rush, Serie, bewertet)
    };
    void panelTraining();
    void loadTraining();
    void saveTraining();
    void collectPuzzles();  // nach einer Analyse: eigene Fehler als Aufgaben
    void startPuzzle(int forced = -1);
    void startOpeningDrill(size_t opening);
    void drillMove(const Move& m);
    void tickDrill();
    void drawDrillBoard();
    bool drillActive() const { return (mode_ == Mode::Training || mode_ == Mode::Practice) && drill_.has_value(); }
    TrainingData training_;
    std::optional<Drill> drill_;
    int trainTab_ = 0;
    char openingFilter_[64] = {};
    int collectedGen_ = -1;
    // Aufgaben aus gespeicherten Partien nachtraeglich sammeln (Hintergrund-Analyse)
    void startHarvest();
    void finishHarvest();  // in pollJobs: fertige Auswertung uebernehmen
    std::vector<std::filesystem::path> harvestCandidates();
    std::future<std::vector<Puzzle>> harvestJob_;
    std::vector<std::string> harvestFiles_;
    std::shared_ptr<std::atomic<int>> harvestDone_ = std::make_shared<std::atomic<int>>(0);
    int harvestTotal_ = 0;

    // --- Ganze Seiten ohne Brett (pages.cpp, stats_panel.cpp) -------------------------------
    // Bereiche, in denen kein Brett gebraucht wird, nutzen die volle Breite fuer Grafiken.
    bool isPageMode() const;
    struct PageFrame {
        float x0 = 0, W = 0, y = 0;  // Inhaltsspalte (zentriert) und naechste freie Zeile
    };
    // Gelbes Kopfband ueber die ganze Breite mit Titel und Untertitel; liefert die Inhaltsspalte
    PageFrame pageHeader(const char* title, const std::string& subtitle, float maxWidth = 1280.0f);
    void pageEnd(const PageFrame& f);
    bool chip(const char* id, const char* label, bool selected, ImVec2 at, float height);  // height in Pixeln
    float chipWidth(const char* label) const;
    void statTile(ImDrawList* dl, ImVec2 a, ImVec2 b, const std::string& value, const char* label, const ImVec4& valueCol);
    void pageBots();
    void pageGames();
    void pageStats();
    void pageSettings();
    void pageTraining();
    bool settingsPart(int part);  // 0 Sprache & Hilfen, 1 Analyse/Klang/Engine, 2 Aussehen; true = geaendert

    // --- Grafiken (viz.cpp) ------------------------------------------------------------------
    ImVec4 scoreColor(double score) const;  // 0 = rot ... 1 = gruen
    void drawMoveStrip(float height);       // ein Kaestchen je Zug in der Farbe seiner Bewertung
    void drawMaterialCurve(float height);   // Materialbilanz ueber die Partie
    void drawThinkTimes(float height);      // Bedenkzeit je Zug
    bool hasThinkTimes() const;
    const std::vector<int>& materialHistory();
    std::vector<int> materialDiff_;
    int materialGen_ = -1, materialPly_ = -1;
    std::vector<int> thinkMs_;  // Bedenkzeit je Halbzug (ms), -1 = unbekannt
    struct GameFacts {
        bool youPlay = false, youWhite = false, standardStart = true;
        double score = -1;  // aus deiner Sicht 1 / 0,5 / 0, -1 = unbeendet oder nicht deine Partie
        std::vector<std::string> san;
        std::vector<int> errorSquares;  // Zielfelder deiner Fehler (x + 8 * y)
        double phaseSum[3] = {};        // Genauigkeit summiert: Eroeffnung, Mittelspiel, Endspiel
        int phaseN[3] = {};
        int hour = -1, weekday = -1;
    };
    std::map<std::string, GameFacts> factsCache_;
    float statsVisuals(float x0, float W, float y);  // Fehler-Karte, Phasen, Tageszeit, Eroeffnungsbaum
    int treeSide_ = 0;                                // Eroeffnungsbaum: 0 Weiss, 1 Schwarz
    void drawTrainingProgress(ImVec2 a, ImVec2 b);
    std::vector<Move> threatMoves() const;
    std::filesystem::path selectedGame_;
    std::map<std::string, Position> gamePosCache_;  // Endstellung je Partie-Datei (Vorschau)
    std::vector<Position> openingPos_;              // Stellung nach jeder Eroeffnungslinie (Karten)
    float pageScroll_ = -1;
    // --- Handy-Layout (phone.cpp) ------------------------------------------------------------
    void framePhone(ImVec2 full);
    void drawTopBarPhone(float height);
    void drawBottomNav(float height);
    void drawMoreSheet(ImVec2 bottomLeft, float width);
    void drawHomePhone();
    void pagePluginsPhone();          // Handy: Plugins als eine Spalte (Liste oder Details)
    bool pluginDetailOpen_ = false;  // Handy: Detailansicht eines Plugins offen
    void touchScroll();  // im aktuellen Fenster: senkrechtes Wischen scrollt
    bool narrow_ = false;
    float bandH_ = 124;  // Hoehe des letzten Kopfbands (die Startseite setzt die Serie hinein)      // Handy-Layout (schmales Hochformat), jedes Bild neu bestimmt
    bool moreOpen_ = false;    // Handy: Menue "Mehr" der unteren Leiste offen
    float touchScrollY_ = 0;   // Handy: Wischen zum Scrollen
    struct TouchScroll {       // je scrollbarem Fenster: Ziehen und Nachgleiten (Schwung)
        bool scrolling = false;
        float anchorMouse = 0, anchorScroll = 0;  // Fingerposition / Scrollstand beim Losgehen
        float pos = 0, vel = 0;                   // Nachgleiten: Position und Tempo (px/s)
        bool flinging = false;
    };
    std::map<unsigned, TouchScroll> touchScrolls_;
    unsigned touchOwner_ = 0;  // Fenster, das den aktuellen Wisch bekommt (innerstes zuerst)
    int openingSide_ = 0;                           // 0 alle, 1 fuer Weiss, 2 fuer Schwarz, 3 geuebt
    // --- Startseite (home_panel.cpp) -----------------------------------------------------------
    void drawHome();
    void drawHomeSimple();  // drei Wege: Gegen Bots, Mehrspieler, Ueben (+ Weiterspielen)
    float gameOptionsRow(float x0, float W, float y, int& tc, int& color);  // Bedenkzeit, Farbe, aktive Mods
    void homePlayButtons(float x, float y, float w, float h, float fontSize);  // Startseite: Bots, Mehrspieler, Ueben
    // "Neue Partie": dorthin, wo man den Gegner waehlt (gleicher Weg wie die laufende Partie)
    void newGameChoice() {
        if (lanActive()) mode_ = Mode::Lan;
        else if (bot_) mode_ = Mode::Bots;
        else {  // zu zweit am Brett
            mode_ = Mode::Lan;
            lanView_ = 0;
        }
    }
    int lanView_ = 0;       // Mehrspieler-Seite: 0 Auswahl (Geraet / WLAN), 1 WLAN
    bool botEditOpen_ = false;  // Bots-Seite: Anpassen-Ansicht offen
    int practiceCat_ = -1;      // Ueben: -1 Uebersicht, sonst Kategorie (Unterseite)
    bool themePending_ = true;  // Farben beim naechsten Bild neu setzen (siehe applyTheme)
    std::filesystem::path homeLastPath_;
    std::optional<Position> homeLastPos_;
    void drawEloCurve(float height, float width = 0);

    // --- Ueben (practice_panel.cpp) ------------------------------------------------------
    // Puzzle Rush, Puzzle-Serie, bewertete Aufgaben, Fehler einer Partie nachspielen, beruehmte Partien,
    // Koordinaten-Training, Solo-Schach, Brett-Editor, Schachuhr, Endspiele, Erfolge
    enum class PracticeKind { None, Rush, Streak, Rated, Retry, Master, Coordinates, Solo, Editor, Clock };
    struct PracticeSession {
        PracticeKind kind = PracticeKind::None;
        int rushMode = 0;       // 0: 3 Minuten, 1: 5 Minuten, 2: ohne Zeit (drei Fehler)
        double endsAt = 0;      // Zeitlimit (ImGui-Zeit), 0 = keins
        double nextAt = 0;      // naechste Aufgabe automatisch ab diesem Zeitpunkt
        int solved = 0, misses = 0;
        bool over = false, newBest = false;
        std::vector<int> used;  // schon gestellte Aufgaben der Sammlung
        std::vector<std::pair<int, bool>> history;  // Aufgabe, geloest?
        int lastDelta = 0;      // bewertete Aufgaben: letzte Aenderung
        std::vector<Puzzle> retry;  // Fehler einer Partie
        int retryIndex = 0;
        // Koordinaten
        bool nameMode = false, asBlack = false, running = false;
        Square target = NoSquare, flashSquare = NoSquare;
        bool flashGood = true;
        double flashUntil = 0;
        std::vector<Square> choices;  // Feld benennen: vier Antworten
        // Solo-Schach
        int soloPieces = 5;
        std::optional<Position> solo, soloStart;
        // Brett-Editor
        std::optional<Position> editor;
        int editorTool = 0;  // 0 Radierer, 1..6 weisse, 7..12 schwarze Figuren
        // Schachuhr
        int clockMinutes = 5, clockInc = 3;
        long long clockMs[2] = {0, 0};
        int clockRunning = -1;  // -1 angehalten, 0 oben, 1 unten
        int clockPaused = -1;   // Pause: wer vorher dran war
        int clockMoves[2] = {0, 0};
        std::chrono::steady_clock::time_point clockLast;
    };
    bool practiceActive() const { return mode_ == Mode::Practice && practice_.kind != PracticeKind::None; }
    void pagePractice();
    void panelPractice();
    void drawPracticeBoard();
    void tickPractice();
    void startRush(PracticeKind kind, int rushMode);
    void nextPracticePuzzle();
    bool startBankPuzzle(int index, bool strict);
    void finishPracticePuzzle(bool solved);
    void endPracticeRun();
    void startRetry();
    void startMasterGame(size_t index);
    void startEndgame(size_t index);
    void startCoordinates();
    void nextCoordinate();
    void startSolo(bool fresh);
    void openEditor(const Position& from);
    void resetChessClock();
    void drawCoordinates();
    void drawSolo();
    void drawEditor();
    void drawChessClock();
    void checkAchievements(bool announce);
    int practiceValue(const std::string& key, int fallback = 0) const;
    void setPracticeValue(const std::string& key, int value);
    PracticeSession practice_;
    std::mt19937 practiceRng_{std::random_device{}()};
    int endgameLesson_ = -1, endgameGen_ = -1;  // laufende Endspiel-Uebung (im Bereich Spielen)
    int oddsChoice_ = 0;          // Vorgabe gegen Bots: 0 keine, 1 Bauer, 2 Springer, 3 Turm, 4 Dame
    bool oddsBotGives_ = true;    // wer die Figur abgibt
    bool oddsGame_ = false;       // laufende Partie mit Vorgabe (ungewertet)
    double achievementsCheckedAt_ = -100;

    // --- Geheime Auswahl vor dem ersten Zug (secret_pick.cpp) ------------------------------
    // Plugins mit rules.secret_pick (z. B. "Geheime Dame"): jede Seite waehlt verdeckt eigene Figuren aus.
    struct SecretPickPhase {
        bool active = false;
        std::vector<Color> queue;          // Menschen, die noch waehlen (Reihenfolge)
        std::vector<Square> chosen;        // Auswahl des aktuellen Spielers
        std::vector<Square> done;          // fertige Auswahl aller Seiten
        bool handover = false;             // zu zweit: Geraet weitergeben, bevor der Naechste waehlt
        bool remoteWaiting = false;        // WLAN-Gastgeber: der Gast waehlt noch (auf seinem Geraet)
        bool sent = false;                 // WLAN-Gast: Auswahl ist zum Gastgeber unterwegs
    };
    bool secretGame() const { return game_.variant().secretPick.count > 0; }
    void beginSecretPick();            // nach dem Aufbau einer neuen Partie
    bool lanReceivePick(const std::string& csv);  // WLAN-Gastgeber: Auswahl des Gastes uebernehmen
    void finishSecretPick();
    void randomSecretPick(Color side, std::vector<Square>& out);
    bool secretPickBoardClick();       // Klick aufs Brett waehrend der Auswahl
    void drawSecretMarks();            // Auswahl bzw. eigene getarnte Figuren markieren
    void secretPickPanel();            // Erklaerung und Knoepfe ueber der Zugliste
    std::optional<Color> secretViewer() const;  // wessen getarnte Figuren gezeigt werden duerfen
    SecretPickPhase pick_;
    bool secretAutoPick_ = false;

    // --- Spielen im WLAN (lan_panel.cpp) -------------------------------------------------
    // Gastgeber (wir laden ein / fordern heraus): Regeln, Plugins und Uhr liegen hier, der Gast bekommt den Stand.
    // Gast (wir wurden herausgefordert): die Partie hier ist ein Spiegel des Gastgebers.
    struct LanFriend {
        std::string id, name;
    };
    struct LanGame {
        int role = 0;  // 0 keine, 1 Gastgeber, 2 Gast
        Color remote = Color::Black;  // Farbe des Gegners
        std::string peerName, peerId, gid;
        bool browserGuest = false;     // Gast spielt im Browser
        bool guestJoined = false;      // Gast hat die Einladung geoeffnet
        std::string drawFrom;          // "w"/"b": wer gerade Remis anbietet
        bool rematchAsked = false;     // Gegner moechte eine Revanche
        std::vector<std::string> plugins;  // Plugins des Gastgebers (Gast: muessen hier installiert sein)
        Variant variant;               // Gast: Variante zum Neuaufbau
        TimeControl tc;
        std::string lastPublished;
        double publishedAt = -100;
        double localMoveAt = 0;        // Gast: eigener Zug, Bestaetigung steht noch aus
        bool lost = false;
    };
    bool lanActive() const { return lanGame_.role != 0; }
    // Laeuft gerade eine Partie, zu der man zurueckkehren kann?
    bool gameInProgress() const { return (game_.ply() > 0 && !game_.outcome().over()) || lanActive() || pick_.active; }
    bool lanRemoteToMove() const { return lanActive() && game_.position().sideToMove() == lanGame_.remote; }
    void lanEnsureStarted();
    void lanLoad();
    void lanSave();
    void lanTick();                    // jedes Bild: Ereignisse abholen, Stand veroeffentlichen
    void lanHandle(const net::LanEvent& e);
    void lanHostGame(const std::string& code, const std::string& token, const std::string& reservedFor,
                     Color guestColor, const std::string& peerName, const std::string& peerId, TimeControl tc,
                     bool browser);
    void lanRematch();
    void lanEnd();                     // laufende WLAN-Partie verlassen (Gastgeber: Einladung schliessen)
    std::string lanStateJson(bool forApp) const;
    void lanApplyRemote(const std::string& json);
    void lanAfterLocalMove();
    bool lanResign();                  // true = erledigt (WLAN-Partie)
    bool lanOfferDraw();
    void pageLan();
    void lanGamePanel();               // im Bereich Spielen ueber der Zugliste
    void lanInviteBlock(float maxQr);  // QR-Code, Link, Kopieren, Schliessen
    bool lanWaitingForGuest() const { return lanGame_.role == 1 && lanGame_.browserGuest && !lanGame_.guestJoined; }
    void drawLanInbox();               // Anfragen und Herausforderungen, ueber allem
    void drawQr(ImDrawList* dl, ImVec2 at, float size, const std::string& text);
    bool lanIsFriend(const std::string& id) const;
    net::LanService lan_;
    std::string lanId_, lanName_;
    std::vector<LanFriend> lanFriends_;
    std::vector<net::LanEvent> lanInbox_;  // offene Anfragen/Herausforderungen
    LanGame lanGame_;
    bool lanLoaded_ = false, lanStarting_ = false;
    int lanTc_ = 4;        // Index in kTimePresets
    int lanColor_ = 2;     // 0 Weiss, 1 Schwarz, 2 Zufall
    char lanNameBuf_[48] = {};
    net::QrCode lanQr_;
    std::string lanQrText_;
    std::string lanAutoChallenge_;  // Tests
    bool lanAutoAccept_ = false;

    // --- Weiteres -----------------------------------------------------------------------
    void createOwnBot();
    void retryStockfish();

    // --- Hilfen ---------------------------------------------------------------
    const Position& viewedPosition() const;
    int viewPly() const { return view_ < 0 ? game_.ply() : view_; }
    bool isLive() const { return view_ < 0; }
    std::string playerName(Color side) const;   // Anzeige (Sprache)
    std::string pgnName(Color side) const;      // fuer Dateien (Deutsch, "Du")
    std::string displayPlayer(const std::string& stored) const;  // gespeicherter Name -> Anzeige
    std::string displaySource(const std::string& source) const;  // "Du – Clubspieler, 26.11.2026" -> Anzeige
    std::string resultTitle(const GameOutcome& out) const;
    std::string moveLabel(int ply) const;
    std::optional<Score> whiteEvalAt(int ply) const;
    const MoveReview* reviewFor(int ply) const;
    std::string pgnText() const;
    void savePgn(bool automatic);
    void setStatus(std::string msg);

    Theme& theme_;
    std::filesystem::path exeDir_;

    Mode mode_ = Mode::Play;
    int playTab_ = 0;  // im Bereich Spielen: 0 Neue Partie, 1 Zuege

    // Variante ansehen: bessere Fortsetzung oder Drohung Zug fuer Zug auf dem Brett zeigen
    struct Preview {
        Position base;
        Position current;
        std::vector<Move> moves;
        int index = 0;
        std::string title;
    };
    std::optional<Preview> preview_;
    int autoAnalysedGen_ = -1;
    int requestedPreview_ = -1;
    bool sandbox_ = false;

    // Elo-Wertung
    PlayerProfile player_;
    int ratedGen_ = -1;  // fuer welche Partie die Wertung schon gebucht ist
    int botElo_ = 0;     // geschaetzte Staerke des aktuellen Bots
    int lastRatedDelta_ = 0;
    bool undoUsed_ = false, hintUsed_ = false, fenGame_ = false;

    Game game_;
    int generation_ = 0;  // steigt bei jeder neuen Partie; alte Hintergrund-Ergebnisse werden verworfen
    int view_ = -1;       // -1 = aktuelle Stellung, sonst Halbzug-Index zum Nachspielen
    double lastMoveTime_ = 0;

    BuiltinEngine builtin_;
    std::unique_ptr<UciEngine> stockfish_;
    std::string engineInfo_;

    std::vector<BotProfile> profiles_;
    int selectedProfile_ = -1;  // -1 = zu zweit am Brett
    int colorChoice_ = 0;       // 0 Weiss, 1 Schwarz, 2 Zufall
    std::shared_ptr<Bot> bot_;
    Color botColor_ = Color::Black;
    std::string lastBotInfo_;
    std::string lastBotSan_;

    std::future<Bot::Choice> botJob_;
    int botJobGen_ = -1, botJobPly_ = -1;
    std::optional<Bot::Choice> pendingBot_;  // fertig gerechnet, wartet auf die Bedenkzeit
    int botDelayMs_ = 0;
    std::chrono::steady_clock::time_point botStarted_;
    int activeProfile_ = -1;  // Profil des laufenden Bots (fuer Live-Aenderungen)
    bool botProfileDirty_ = false;
    bool openEditor_ = false;

    // Uhr
    int tcPreset_ = 0;  // Index in kTimePresets, letzter = eigene
    float customMinutes_ = 10.0f;
    int customIncrement_ = 0;
    Clock clock_;
    std::vector<Clock::Snapshot> clockHistory_;  // Stand vor jedem Halbzug
    std::chrono::steady_clock::time_point lastTick_ = std::chrono::steady_clock::now();

    std::future<GameAnalysis> analysisJob_;
    std::shared_ptr<std::atomic<int>> progressDone_ = std::make_shared<std::atomic<int>>(0);
    std::shared_ptr<std::atomic<int>> progressTotal_ = std::make_shared<std::atomic<int>>(0);
    std::shared_ptr<std::atomic<bool>> analysisStop_ = std::make_shared<std::atomic<bool>>(false);
    int analysisJobGen_ = -1, analysisJobPly_ = -1;
    std::optional<GameAnalysis> analysis_;
    int analysisPly_ = -1;
    int analysisDepth_ = 14;

    // Tipp: Engine schlaegt einen Zug fuer die aktuelle Stellung vor
    std::future<SearchResult> hintJob_;
    int hintJobGen_ = -1, hintJobPly_ = -1;
    std::optional<Move> hint_;
    int hintGen_ = -1, hintPly_ = -1;

    BoardView board_;
    AssistSettings settings_;
    bool flipped_ = false;
    bool zen_ = false;
    bool resultDismissed_ = false;
    bool autoplay_ = false;  // Partie nachspielen: Zuege laufen von selbst ab
    double autoplayAt_ = 0;
    int autoplayTarget_ = -1;     // Zeitraffer: hier anhalten (Ansicht), -1 = bis zum Ende
    double autoplayStep_ = 0.9;   // Sekunden pro Zug
    // Zeitraffer in der Analyse: schnell ueber ruhige Zuege, Halt am naechsten wichtigen Moment
    std::vector<int> keyMoments() const;  // Ansichten (Halbzug + 1) mit Fehlern, starken Zuegen, Umschwuengen
    void startTimelapse();
    int lastScrolledPly_ = -1;

    // Gespeicherte Partien: Liste im Bereich Partien; eine geoeffnete Partie behaelt ihre Namen und Tags
    struct SavedGame {
        std::filesystem::path path;
        std::string white, black, result, date, opening;
        std::string title, collection;  // aus [Title] und [Collection] (Sammlungen)
        int moves = 0;
        std::optional<double> accuracyYou;  // nur mit Bewertungen und wenn "Du" mitgespielt hat
        std::array<int, kQualityCount> countsYou{};
    };
    char gamesFilter_[64] = {};
    int gamesResultFilter_ = 0;  // 0 alle, 1 Siege, 2 Remis, 3 Niederlagen
    std::vector<SavedGame> savedGames_;
    double gamesScannedAt_ = -1000;
    PgnTags loadedTags_;
    const GameFacts& gameFacts(const SavedGame& g);  // einmal je Datei ausgewertet (viz.cpp)

    std::filesystem::path savePath_;
    int savedGen_ = -1;
    std::string status_;
    double statusUntil_ = 0;
    char fenInput_[256] = {};
    int requestedTab_ = -1;
};

}  // namespace chess::ui
