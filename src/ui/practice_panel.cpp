// Bereich "Üben": was große Schachseiten bieten, lokal und ohne Konto
//  - Puzzle Rush (3 / 5 Minuten, ohne Zeit bis drei Fehler), Puzzle-Serie, bewertete Aufgaben
//  - Fehler einer analysierten Partie nachspielen
//  - Berühmte Partien mitraten, Endspiele gegen die Engine
//  - Koordinaten-Training, Solo-Schach, Brett-Editor, Schachuhr fürs echte Brett
//  - Erfolge

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"
#include "ui/gui_internal.hpp"

#include "app/environment.hpp"
#include "core/fen.hpp"
#include "core/notation.hpp"
#include "ui/icons.hpp"
#include "core/openings.hpp"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <functional>
#include <set>
#include <sstream>

namespace chess::ui {

namespace {

ImVec4 alpha(ImVec4 c, float a) {
    c.w = a;
    return c;
}

long long nowSeconds() { return static_cast<long long>(std::time(nullptr)); }

std::string today() { return env::timestamp().substr(0, 10); }

// "m:ss" bzw. "0:07.3" unter zehn Sekunden
std::string clockText(long long ms) {
    ms = std::max(0LL, ms);
    char buf[32];
    if (ms < 10000)
        std::snprintf(buf, sizeof(buf), "0:%02lld.%lld", ms / 1000, (ms % 1000) / 100);
    else
        std::snprintf(buf, sizeof(buf), "%lld:%02lld", ms / 60000, (ms / 1000) % 60);
    return buf;
}

const char* kRushNames[3] = {"3 Minuten", "5 Minuten", "Überleben"};

}  // namespace

// ===========================================================================
// Gespeicherte Werte (TrainingData::practice)
// ===========================================================================

int GuiApp::practiceValue(const std::string& key, int fallback) const {
    const auto it = training_.practice.find(key);
    return it == training_.practice.end() ? fallback : it->second;
}

void GuiApp::setPracticeValue(const std::string& key, int value) { training_.practice[key] = value; }

// ===========================================================================
// Aufgaben aus der Sammlung: Rush, Serie, bewertet
// ===========================================================================

bool GuiApp::startBankPuzzle(int index, bool strict) {
    const auto& bank = puzzleBank();
    if (index < 0 || index >= static_cast<int>(bank.size())) return false;
    const BankPuzzle& b = bank[static_cast<size_t>(index)];
    try {
        Drill d;
        d.start = fromFen(PieceRegistry::standard(), b.fen);
        d.current = d.start;
        Position walk = d.start;
        for (const std::string& u : b.line) {
            const auto m = parseUciMove(walk, u);
            if (!m) return false;
            d.line.push_back(*m);
            walk.makeMove(*m);
        }
        d.user = d.start.sideToMove();
        d.title = tr(puzzleThemeName(b.theme));
        d.subtitle = std::string(d.user == Color::White ? tr("Weiß") : tr("Schwarz")) + tr(" am Zug");
        d.bank = index;
        d.practice = true;
        d.strict = strict;
        drill_ = std::move(d);
        board_.cancel();
        practice_.used.push_back(index);
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

void GuiApp::startRush(PracticeKind kind, int rushMode) {
    practice_ = PracticeSession{};
    practice_.kind = kind;
    practice_.rushMode = rushMode;
    if (kind == PracticeKind::Rush && rushMode < 2) practice_.endsAt = ImGui::GetTime() + (rushMode == 0 ? 180.0 : 300.0);
    mode_ = Mode::Practice;
    nextPracticePuzzle();
}

void GuiApp::nextPracticePuzzle() {
    // Die letzte Aufgabe bleibt stehen, bis die naechste da ist (am Ende eines Laufs sieht man sie weiter)
    PracticeSession& p = practice_;
    if (p.over) return;
    if (p.kind == PracticeKind::Retry) {
        if (p.retryIndex >= static_cast<int>(p.retry.size())) {
            endPracticeRun();
            return;
        }
        const Puzzle& pz = p.retry[static_cast<size_t>(p.retryIndex)];
        try {
            Drill d;
            d.start = fromFen(PieceRegistry::standard(), pz.fen);
            d.current = d.start;
            Position tmp = d.start;
            const auto best = parseUciMove(tmp, pz.bestUci);
            if (!best) throw std::runtime_error("bad move");
            d.line = {*best};
            d.user = d.start.sideToMove();
            d.title = tr("Finde den besseren Zug");
            d.subtitle = tr("In der Partie kam ") + figurine(pz.playedSan) + " – " + tr(pz.theme) + ".";
            d.practice = true;
            drill_ = std::move(d);
            board_.cancel();
        } catch (const std::exception&) {
            ++p.retryIndex;
            nextPracticePuzzle();
        }
        return;
    }
    const int target = p.kind == PracticeKind::Rated ? practiceValue("puzzleRating", 1000) : rushTargetRating(p.solved);
    const int pick = pickBankPuzzle(target, p.used, practiceRng_);
    if (pick < 0 || !startBankPuzzle(pick, true)) {
        endPracticeRun();  // Sammlung aufgebraucht
        return;
    }
}

void GuiApp::finishPracticePuzzle(bool solved) {
    PracticeSession& p = practice_;
    if (!drill_) return;
    p.history.push_back({drill_->bank, solved});
    const double now = ImGui::GetTime();
    switch (p.kind) {
        case PracticeKind::Rush:
            solved ? ++p.solved : ++p.misses;
            if (p.misses >= 3) endPracticeRun();
            p.nextAt = now + (solved ? 0.45 : 1.6);
            break;
        case PracticeKind::Streak:
            if (solved) {
                ++p.solved;
                p.nextAt = now + 0.6;
            } else {
                endPracticeRun();
            }
            break;
        case PracticeKind::Rated: {
            const int before = practiceValue("puzzleRating", 1000);
            const int n = practiceValue("puzzleRated");
            const int rating = puzzleBank()[static_cast<size_t>(drill_->bank)].rating;
            const int after = updatePuzzleRating(before, rating, solved, n);
            p.lastDelta = after - before;
            setPracticeValue("puzzleRating", after);
            setPracticeValue("puzzleRated", n + 1);
            setPracticeValue("puzzleRatingPeak", std::max(after, practiceValue("puzzleRatingPeak", 1000)));
            solved ? ++p.solved : ++p.misses;
            saveTraining();
            break;
        }
        case PracticeKind::Retry:
            solved ? ++p.solved : ++p.misses;
            ++p.retryIndex;
            break;
        default: break;
    }
}

void GuiApp::endPracticeRun() {
    PracticeSession& p = practice_;
    if (p.over) return;
    p.over = true;
    p.nextAt = 0;
    if (drill_) drill_->done = true;
    if (p.kind == PracticeKind::Rush) {
        const std::string key = "rushBest" + std::to_string(p.rushMode);
        if (p.solved > practiceValue(key)) {
            setPracticeValue(key, p.solved);
            p.newBest = p.solved > 0;
        }
    } else if (p.kind == PracticeKind::Streak) {
        if (p.solved > practiceValue("streakBest")) {
            setPracticeValue("streakBest", p.solved);
            p.newBest = p.solved > 0;
        }
    }
    if (p.kind == PracticeKind::Rush || p.kind == PracticeKind::Streak) {
        // Tagesverlauf: geloeste Aufgaben zaehlen fuer die Serie gespielter Tage
        setPracticeValue("day:" + today(), practiceValue("day:" + today()) + p.solved);
        playSound(p.newBest ? Sound::Kind::Correct : Sound::Kind::Move);
    }
    saveTraining();
}

// Fehler der gerade analysierten Partie als kleine Uebung (wie "Aus Fehlern lernen")
void GuiApp::startRetry() {
    if (!analysis_) return;
    std::optional<Color> side;
    if (bot_) side = opposite(botColor_);
    else if (pgnName(Color::White) == "Du") side = Color::White;
    else if (pgnName(Color::Black) == "Du") side = Color::Black;
    auto list = puzzlesFromAnalysis(game_, *analysis_, side, "", nowSeconds());
    if (list.empty()) {
        setStatus(tr("In dieser Partie gibt es keine Fehler zum Üben."));
        return;
    }
    practice_ = PracticeSession{};
    practice_.kind = PracticeKind::Retry;
    practice_.retry = std::move(list);
    mode_ = Mode::Practice;
    nextPracticePuzzle();
}

// ===========================================================================
// Beruehmte Partien, Endspiele
// ===========================================================================

void GuiApp::startMasterGame(size_t index) {
    if (index >= masterGames().size()) return;
    const MasterGame& g = masterGames()[index];
    practice_ = PracticeSession{};
    practice_.kind = PracticeKind::Master;
    Drill d;
    d.start = Game().position();
    d.current = d.start;
    Position walk = d.start;
    std::istringstream ss(g.moves);
    for (std::string san; ss >> san;) {
        const auto m = parseMove(walk, san);
        if (!m) break;
        d.line.push_back(*m);
        walk.makeMove(*m);
    }
    d.user = g.youWhite ? Color::White : Color::Black;
    d.title = tr(g.name);
    d.subtitle = std::string(tr("Du spielst ")) + (g.youWhite ? tr("Weiß") : tr("Schwarz")) +
                 tr(". Finde die Züge des Siegers – nach zwei Fehlversuchen zeigt ein Pfeil den Zug.");
    d.master = static_cast<int>(index);
    d.practice = true;
    d.replyAt = ImGui::GetTime() + 0.5;
    drill_ = std::move(d);
    board_.cancel();
    mode_ = Mode::Practice;
}

void GuiApp::startEndgame(size_t index) {
    if (index >= endgameLessons().size()) return;
    const EndgameLesson& l = endgameLessons()[index];
    // Gegner: der staerkste Bot (volle Engine)
    int best = -1, bestElo = -1;
    for (size_t i = 0; i < profiles_.size(); ++i) {
        const int e = estimatedBotElo(profiles_[i], stockfish_ != nullptr);
        if (e > bestElo) bestElo = e, best = static_cast<int>(i);
    }
    if (best < 0) return;
    const Position p = fromFen(PieceRegistry::standard(), l.fen);
    selectedProfile_ = best;
    colorChoice_ = p.sideToMove() == Color::White ? 0 : 1;
    for (int i = 0; i < detail::kTimePresetCount; ++i)
        if (detail::kTimePresets[i].minutes == 0) tcPreset_ = i;  // ohne Uhr
    loadFen(l.fen);
    endgameLesson_ = static_cast<int>(index);
    endgameGen_ = generation_;
    mode_ = Mode::Play;
    playTab_ = 1;
    setStatus(tr(l.hint));
}

// ===========================================================================
// Koordinaten, Solo-Schach, Editor, Uhr
// ===========================================================================

void GuiApp::startCoordinates() {
    practice_.running = true;
    practice_.solved = practice_.misses = 0;
    practice_.over = false;
    practice_.newBest = false;
    practice_.endsAt = ImGui::GetTime() + 30.0;
    nextCoordinate();
}

void GuiApp::nextCoordinate() {
    PracticeSession& p = practice_;
    Square t;
    do t = static_cast<Square>(practiceRng_() % 64);
    while (t == p.target);
    p.target = t;
    if (p.nameMode) {
        // vier Antworten, eine davon richtig - die anderen in der Naehe, damit es nicht zu leicht ist
        p.choices = {t};
        while (p.choices.size() < 4) {
            const int f = std::clamp(t % 8 + static_cast<int>(practiceRng_() % 5) - 2, 0, 7);
            const int r = std::clamp(t / 8 + static_cast<int>(practiceRng_() % 5) - 2, 0, 7);
            const Square c = r * 8 + f;
            if (std::find(p.choices.begin(), p.choices.end(), c) == p.choices.end()) p.choices.push_back(c);
        }
        std::shuffle(p.choices.begin(), p.choices.end(), practiceRng_);
    }
}

void GuiApp::startSolo(bool fresh) {
    PracticeSession& p = practice_;
    if (fresh || !p.soloStart) p.soloStart = soloChessPosition(p.soloPieces, practiceRng_);
    p.solo = p.soloStart;
    p.over = false;
    board_.cancel();
}

void GuiApp::openEditor(const Position& from) {
    practice_ = PracticeSession{};
    practice_.kind = PracticeKind::Editor;
    practice_.editor = from;
    practice_.editorTool = 1;
    mode_ = Mode::Practice;
}

void GuiApp::resetChessClock() {
    PracticeSession& p = practice_;
    p.clockMs[0] = p.clockMs[1] = static_cast<long long>(p.clockMinutes) * 60000;
    p.clockRunning = -1;
    p.clockPaused = -1;
    p.clockMoves[0] = p.clockMoves[1] = 0;
    p.over = false;
}

// ===========================================================================
// Ablauf je Bild
// ===========================================================================

void GuiApp::tickPractice() {
    const double now = ImGui::GetTime();
    PracticeSession& p = practice_;
    // Uebungs-Aufgaben gehoeren nur in den Bereich Ueben, Training-Aufgaben nur ins Training
    if (drill_ && drill_->practice != (mode_ == Mode::Practice) && (mode_ == Mode::Practice || mode_ == Mode::Training)) {
        drill_.reset();
        if (mode_ == Mode::Practice) p.kind = PracticeKind::None;
    }
    if (mode_ == Mode::Practice && !drill_ && !p.over &&
        (p.kind == PracticeKind::Rush || p.kind == PracticeKind::Streak || p.kind == PracticeKind::Rated ||
         p.kind == PracticeKind::Retry || p.kind == PracticeKind::Master))
        p.kind = PracticeKind::None;  // Aufgabe weg (z. B. im Training gewesen): zurueck zur Uebersicht
    if (mode_ == Mode::Practice) {
        if ((p.kind == PracticeKind::Rush || p.kind == PracticeKind::Streak) && !p.over) {
            if (p.endsAt > 0 && now >= p.endsAt) endPracticeRun();
            else if (drill_ && drill_->done && p.nextAt > 0 && now >= p.nextAt) {
                p.nextAt = 0;
                nextPracticePuzzle();
            }
        }
        if (p.kind == PracticeKind::Coordinates && p.running && now >= p.endsAt) {
            p.running = false;
            p.over = true;
            const std::string key = p.nameMode ? "coordNameBest" : "coordBest";
            if (p.solved > practiceValue(key)) {
                setPracticeValue(key, p.solved);
                p.newBest = true;
            }
            saveTraining();
            playSound(Sound::Kind::Correct);
        }
    }
    // Schachuhr laeuft auch, wenn man kurz woanders hinschaut
    if (p.kind == PracticeKind::Clock && p.clockRunning >= 0 && !p.over) {
        const auto t = std::chrono::steady_clock::now();
        const long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(t - p.clockLast).count();
        p.clockLast = t;
        p.clockMs[p.clockRunning] -= ms;
        if (p.clockMs[p.clockRunning] <= 0) {
            p.clockMs[p.clockRunning] = 0;
            p.over = true;
            playSound(Sound::Kind::End);
        }
    }
    // Endspiel-Uebung: geschafft?
    if (endgameLesson_ >= 0 && endgameGen_ == generation_ && bot_) {
        const EndgameLesson& l = endgameLessons()[static_cast<size_t>(endgameLesson_)];
        const GameOutcome out = game_.outcome();
        const Color me = opposite(botColor_);
        const bool won = out.result == (me == Color::White ? GameResult::WhiteWins : GameResult::BlackWins);
        const bool lost = out.result == (me == Color::White ? GameResult::BlackWins : GameResult::WhiteWins);
        // Remis halten: geschafft bei Remis oder nach 30 eigenen Zuegen ohne Verlust
        const bool held = !l.goalWin && (out.result == GameResult::Draw || (!out.over() && game_.ply() >= 60));
        if (won || held) {
            const std::string key = "endgame" + std::to_string(endgameLesson_);
            setPracticeValue(key, practiceValue(key) + 1);
            saveTraining();
            setStatus(std::string(tr("Endspiel geschafft: ")) + tr(l.name));
            playSound(Sound::Kind::Correct);
            endgameGen_ = -1;
        } else if (lost || out.over()) {
            setStatus(tr("Nicht geschafft – versuch es noch einmal."));
            endgameGen_ = -1;
        }
    }
    if (now - achievementsCheckedAt_ > 3.0) {
        const bool first = achievementsCheckedAt_ < 0;
        achievementsCheckedAt_ = now;
        checkAchievements(!first);
    }
}

void GuiApp::checkAchievements(bool announce) {
    AchievementFacts f;
    f.games = player_.games;
    f.wins = player_.wins;
    f.draws = player_.draws;
    f.rating = player_.rating;
    f.peakRating = player_.peak;
    f.bestBeatenElo = practiceValue("bestBeaten");
    f.bestAccuracy = practiceValue("bestAccuracy");
    f.brilliants = practiceValue("brilliants");
    for (const auto& [day, n] : training_.solvedOn) f.puzzlesSolved += n;
    for (const Puzzle& p : training_.puzzles) f.puzzlesLearned += p.box >= 5 ? 1 : 0;
    for (const auto& [name, n] : training_.openingClean) f.openingsClean += n > 0 ? 1 : 0;
    // Serie: Tage mit Partie, geloester Aufgabe oder Uebung
    {
        std::set<std::string> days;
        for (const SavedGame& g : savedGames_) {
            const std::string stem = g.path.stem().string();
            if (stem.size() >= 10) days.insert(stem.substr(0, 10));
        }
        for (const auto& [day, n] : training_.solvedOn) days.insert(day);
        for (const auto& [key, n] : training_.practice)
            if (key.rfind("day:", 0) == 0) days.insert(key.substr(4));
        auto dayStr = [](int back) {
            const std::time_t t = std::time(nullptr) - static_cast<std::time_t>(back) * 24 * 3600;
            const std::tm tm = env::localTime(t);
            char buf[16];
            std::strftime(buf, sizeof(buf), "%Y-%m-%d", &tm);
            return std::string(buf);
        };
        const int start = days.count(dayStr(0)) ? 0 : 1;
        int streak = 0;
        while (days.count(dayStr(start + streak))) ++streak;
        f.dayStreak = std::max(streak, practiceValue("dayStreakBest"));
        if (streak > practiceValue("dayStreakBest")) setPracticeValue("dayStreakBest", streak);
    }
    std::vector<std::string> fresh;
    for (const std::string& id : earnedAchievements(f, training_.practice))
        if (practiceValue("ach:" + id) == 0) {
            const std::string d = today();  // "2026-11-28" -> 20261128
            std::string digits;
            for (char ch : d)
                if (std::isdigit(static_cast<unsigned char>(ch))) digits += ch;
            setPracticeValue("ach:" + id, digits.empty() ? 1 : std::atoi(digits.c_str()));
            fresh.push_back(id);
        }
    if (fresh.empty()) return;
    saveTraining();
    if (!announce) return;
    for (const Achievement& a : achievements())
        if (a.id == fresh.front()) {
            std::string msg = std::string(tr("Erfolg: ")) + tr(a.title);
            if (fresh.size() > 1) msg += " (+" + std::to_string(fresh.size() - 1) + ")";
            setStatus(msg);
            playSound(Sound::Kind::Correct);
        }
}

// ===========================================================================
// Uebersicht (ganze Seite)
// ===========================================================================

void GuiApp::pagePractice() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    if (practice_.kind == PracticeKind::Clock) {
        drawChessClock();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    ImFont* f = ImGui::GetFont();
    // Uebersicht: eine Empfehlung + sechs Kategorien. Ein Tipp oeffnet die Unterseite der Kategorie.
    struct Category {
        const Icon* glyph;
        const char* title;
        const char* desc;
    };
    const Category cats[6] = {
        {&icon::training, tr("Deine Fehler & Eröffnungen"), tr("Aufgaben aus deinen eigenen Partien und die ersten Züge bekannter Eröffnungen.")},
        {&icon::bolt, tr("Taktik"), tr("Puzzle Rush, Serie und bewertete Aufgaben – Kombinationen sehen lernen.")},
        {&icon::grid, tr("Brettblick & Werkzeuge"), tr("Koordinaten, Solo-Schach, Brett-Editor und Schachuhr.")},
        {&icon::flag, tr("Endspiele"), tr("Wichtige Endspiele gegen die Engine gewinnen oder halten.")},
        {&icon::book, tr("Berühmte Partien"), tr("Klassiker Zug für Zug mitraten.")},
        {&icon::medal, tr("Erfolge"), tr("Was du schon geschafft hast – und was noch fehlt.")},
    };
    const int cat = std::clamp(practiceCat_, -1, 5);
    PageFrame pf = cat < 0 ? pageHeader(tr("Üben"), tr("Wähle, was du üben willst – oder nimm einfach die Empfehlung."), 1640.0f)
                           : pageHeader(cats[cat].title, cats[cat].desc);
    const float gap = 16 * s, pad = 16 * s;
    float y = pf.y;
    const int cols = narrow_ ? 1 : pf.W > 1000 * s ? 3 : 2;
    const float cw = (pf.W - (cols - 1) * gap) / cols;

    if (cat < 0) {
        ImDrawList* odl = ImGui::GetWindowDrawList();
        const size_t due = duePuzzles(training_, static_cast<long long>(std::time(nullptr))).size();
        int egDone = 0, mgDone = 0, achHave = 0;
        for (size_t i = 0; i < endgameLessons().size(); ++i) egDone += practiceValue("endgame" + std::to_string(i)) > 0 ? 1 : 0;
        for (size_t i = 0; i < masterGames().size(); ++i) mgDone += practiceValue("masterMiss" + std::to_string(i)) > 0 ? 1 : 0;
        for (const Achievement& a : achievements()) achHave += practiceValue(std::string("ach:") + a.id) > 0 ? 1 : 0;

        // --- Lernweg: Stationen quer durch alle Bereiche, immer etwas schwerer -----------------------
        struct Station {
            const Icon* glyph;
            std::string title, goal;
            bool done;
            std::function<void()> start;
        };
        std::vector<Station> road;
        auto addEndgame = [&](size_t i) {
            if (i >= endgameLessons().size()) return;
            road.push_back({&icon::flag, tr(endgameLessons()[i].name),
                            endgameLessons()[i].goalWin ? tr("gewinnen") : tr("Remis halten"),
                            practiceValue("endgame" + std::to_string(i)) > 0, [this, i] { startEndgame(i); }});
        };
        auto addOpening = [&](const char* name) {
            const auto& list = openings();
            for (size_t i = 0; i < list.size(); ++i)
                if (list[i].name == name) {
                    road.push_back({&icon::book, list[i].displayName(english()), tr("einmal fehlerfrei"),
                                    training_.openingClean.count(name) && training_.openingClean.at(name) > 0, [this, i] {
                                        trainTab_ = 1;
                                        mode_ = Mode::Training;
                                        startOpeningDrill(i);
                                    }});
                    return;
                }
        };
        auto addGoal = [&](const Icon& glyph, const char* title, const std::string& goal, bool done, std::function<void()> fn) {
            road.push_back({&glyph, tr(title), goal, done, std::move(fn)});
        };
        const int rushBest = std::max({practiceValue("rushBest0"), practiceValue("rushBest1"), practiceValue("rushBest2")});
        const int streak = practiceValue("streakBest"), rating = practiceValue("puzzleRating", 1000);
        auto coords = [this] {
            practice_ = PracticeSession{};
            practice_.kind = PracticeKind::Coordinates;
            startCoordinates();
        };
        addGoal(icon::grid, "Koordinaten", tr("10 Felder in 30 s"), practiceValue("coordBest") >= 10, coords);
        addEndgame(0);
        addOpening("Italienische Partie");
        addGoal(icon::fire, "Puzzle-Serie", tr("5 am Stück"), streak >= 5, [this] { startRush(PracticeKind::Streak, 0); });
        addEndgame(1);
        addOpening("Sizilianische Verteidigung");
        addGoal(icon::bolt, "Puzzle Rush", tr("10 Punkte"), rushBest >= 10, [this] { startRush(PracticeKind::Rush, 0); });
        addEndgame(2);
        if (!masterGames().empty())
            road.push_back({&icon::book, tr(masterGames()[0].name), tr("mitraten"), practiceValue("masterMiss0") > 0,
                            [this] { startMasterGame(0); }});
        addGoal(icon::rating, "Bewertete Aufgaben", tr("Wertung 1200"), rating >= 1200, [this] { startRush(PracticeKind::Rated, 0); });
        addOpening("Damengambit");
        addEndgame(3);
        addGoal(icon::fire, "Puzzle-Serie", tr("15 am Stück"), streak >= 15, [this] { startRush(PracticeKind::Streak, 0); });
        addOpening("Französische Verteidigung");
        addEndgame(4);
        addGoal(icon::bolt, "Puzzle Rush", tr("20 Punkte"), rushBest >= 20, [this] { startRush(PracticeKind::Rush, 0); });
        if (masterGames().size() > 1)
            road.push_back({&icon::book, tr(masterGames()[1].name), tr("mitraten"), practiceValue("masterMiss1") > 0,
                            [this] { startMasterGame(1); }});
        addGoal(icon::rating, "Bewertete Aufgaben", tr("Wertung 1500"), rating >= 1500, [this] { startRush(PracticeKind::Rated, 0); });
        int current = -1;  // erste noch offene Station
        int doneCount = 0;
        for (size_t i = 0; i < road.size(); ++i) {
            if (road[i].done) ++doneCount;
            else if (current < 0) current = static_cast<int>(i);
        }

        // Layout: PC links ein schmales Menue, rechts der Weg; Handy alles untereinander
        const bool side = !narrow_ && pf.W > 980 * s;
        const float leftW = side ? std::clamp(pf.W * 0.26f, 320 * s, 400 * s) : pf.W;
        const float roadX = side ? pf.x0 + leftW + 2 * gap : pf.x0;
        const float roadW = side ? pf.W - leftW - 2 * gap : pf.W;
        float ly = y;  // linke Spalte

        // Empfehlung: faellige Fehler zuerst, sonst die naechste Station
        {
            std::string what, why;
            std::function<void()> go;
            if (due > 0) {
                what = tr("Deine Fehler wiederholen");
                why = std::to_string(due) + tr(" Aufgaben aus deinen Partien sind heute dran.");
                go = [this] {
                    trainTab_ = 0;
                    mode_ = Mode::Training;
                    startPuzzle();
                };
            } else if (current >= 0) {
                what = road[static_cast<size_t>(current)].title;
                why = tr("Nächste Station auf deinem Weg: ") + road[static_cast<size_t>(current)].goal;
                go = road[static_cast<size_t>(current)].start;
            } else {
                what = tr("Puzzle-Serie");
                why = tr("Wie weit kommst du heute ohne Fehler?");
                go = [this] { startRush(PracticeKind::Streak, 0); };
            }
            const float h = 104 * s;
            const ImVec2 a(pf.x0, ly), b(pf.x0 + leftW, ly + h);
            ImGui::SetCursorScreenPos(a);
            const bool clicked = ImGui::InvisibleButton("##rec", ImVec2(leftW, h));
            const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
            odl->AddRectFilled(ImVec2(a.x + 5 * s, a.y + 5 * s), ImVec2(b.x + 5 * s, b.y + 5 * s), Theme::u32(c.ink));
            theme_.box(odl, a, b, hovered ? c.highlight : c.accent, 2.0f);
            const ImU32 tc = Theme::u32(hovered ? c.highlightText : c.accentText);
            Theme::glyphCentered(odl, theme_.body, 30 * s, ImVec2(a.x + 32 * s, a.y + h * 0.5f), tc, icon::start);
            odl->PushClipRect(a, b, true);
            odl->AddText(f, 13 * s, ImVec2(a.x + 62 * s, a.y + 12 * s), tc, tr("Empfohlen als Nächstes"));
            odl->AddText(sf, 18 * s, ImVec2(a.x + 62 * s, a.y + 30 * s), tc, what.c_str());
            odl->AddText(f, 13.5f * s, ImVec2(a.x + 62 * s, a.y + 58 * s), tc, why.c_str(), nullptr, b.x - a.x - 76 * s);
            odl->PopClipRect();
            if (clicked && go) go();
            ly += h + gap;
        }

        // Kategorien als kompaktes Menue (Zeilen mit Kennzahl und Pfeil)
        auto categories = [&](float x, float w, float yy) {
            const std::string stats[6] = {
                due > 0 ? std::to_string(due) + tr(" fällig") : std::string(tr("alles erledigt")),
                tr("Wertung ") + std::to_string(rating),
                tr("4 Werkzeuge"),
                std::to_string(egDone) + " / " + std::to_string(endgameLessons().size()),
                std::to_string(mgDone) + " / " + std::to_string(masterGames().size()),
                std::to_string(achHave) + " / " + std::to_string(achievements().size()),
            };
            const float rh = 54 * s;
            theme_.box(odl, ImVec2(x, yy), ImVec2(x + w, yy + 6 * rh), c.surface, 1.5f);
            for (int i = 0; i < 6; ++i) {
                const ImVec2 a(x, yy + i * rh), b(x + w, a.y + rh);
                ImGui::SetCursorScreenPos(a);
                ImGui::PushID(2000 + i);
                const bool clicked = ImGui::InvisibleButton("##cat", ImVec2(w, rh));
                const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
                ImGui::PopID();
                if (hovered) odl->AddRectFilled(ImVec2(a.x + 2 * s, a.y + 2 * s), ImVec2(b.x - 2 * s, b.y - 2 * s), Theme::u32(c.surfaceRaised));
                if (i > 0) odl->AddLine(ImVec2(a.x + 14 * s, a.y), ImVec2(b.x - 14 * s, a.y), Theme::u32(c.border), 1.0f);
                Theme::glyphCentered(odl, theme_.body, 22 * s, ImVec2(a.x + 26 * s, a.y + rh * 0.5f), Theme::u32(c.accent), *cats[i].glyph);
                odl->PushClipRect(a, ImVec2(b.x - 34 * s, b.y), true);
                odl->AddText(sf, 15 * s, ImVec2(a.x + 50 * s, a.y + 9 * s), Theme::u32(c.text), cats[i].title);
                odl->AddText(f, 12.5f * s, ImVec2(a.x + 50 * s, a.y + 31 * s), Theme::u32(c.textMuted), stats[i].c_str());
                odl->PopClipRect();
                Theme::glyphCentered(odl, theme_.body, 22 * s, ImVec2(b.x - 20 * s, a.y + rh * 0.5f), Theme::u32(c.textMuted),
                                     icon::chevronRight);
                if (clicked) {
                    practiceCat_ = i;
                    pageScroll_ = 0;
                }
            }
            return yy + 6 * rh + gap;
        };

        // Erfolge klein: nur die geschafften als Medaillen, Rest als Zahl
        auto medals = [&](float x, float w, float yy) {
            const std::string head = std::string(tr("Erfolge")) + "  " + std::to_string(achHave) + " / " + std::to_string(achievements().size());
            odl->AddText(sf, 15 * s, ImVec2(x, yy), Theme::u32(c.text), head.c_str());
            yy += 26 * s;
            const float m = 34 * s;
            float mx = x;
            for (const Achievement& a : achievements()) {
                if (practiceValue(std::string("ach:") + a.id) <= 0) continue;
                if (mx + m > x + w) {
                    mx = x;
                    yy += m + 6 * s;
                }
                const ImVec2 ctr(mx + m * 0.5f, yy + m * 0.5f);
                odl->AddCircleFilled(ctr, m * 0.5f, Theme::u32(c.highlight));
                odl->AddCircle(ctr, m * 0.5f, Theme::u32(c.ink), 0, 1.5f * s);
                Theme::glyphCentered(odl, theme_.body, 20 * s, ctr, Theme::u32(c.highlightText), icon::medal);
                if (ImGui::IsMouseHoveringRect(ImVec2(mx, yy), ImVec2(mx + m, yy + m)))
                    ImGui::SetTooltip("%s\n%s", tr(a.title), tr(a.desc));
                mx += m + 6 * s;
            }
            if (achHave == 0) odl->AddText(f, 13 * s, ImVec2(x, yy), Theme::u32(c.textMuted), tr("Noch keine – die erste kommt schnell."));
            yy += m + 4 * s;
            ImGui::SetCursorScreenPos(ImVec2(x, yy));
            ImGui::PushStyleColor(ImGuiCol_Text, c.accent);
            if (ImGui::SmallButton(tr("Alle Erfolge ansehen"))) practiceCat_ = 5;
            ImGui::PopStyleColor();
            return ImGui::GetItemRectMax().y + gap;
        };

        if (side) {
            ly = categories(pf.x0, leftW, ly);
            ly = medals(pf.x0, leftW, ly);
        }

        // --- Der Weg: schlichte Linie in Schlangenform, Station fuer Station ---------------------------
        float ry = side ? y : ly;
        {
            const std::string head = std::string(tr("Dein Lernweg")) + "  " + std::to_string(doneCount) + " / " + std::to_string(road.size());
            odl->AddText(hf, 22 * s, ImVec2(roadX, ry), Theme::u32(c.text), head.c_str());
            ry += 48 * s;
        }
        // Wie viele Stationen pro Reihe? Nach der Breite: jede Station bekommt mindestens ~200 px
        const float margin = (narrow_ ? 34 : 52) * s;  // Platz fuer die Bogen am Rand
        const int perRow = std::clamp(static_cast<int>((roadW - 2 * margin) / (200 * s)) + 1, 2, 6);
        const float stepX = (roadW - 2 * margin) / (perRow - 1);
        const float rowH = (narrow_ ? 150 : 172) * s;
        const float r = (narrow_ ? 20 : 22) * s;
        std::vector<ImVec2> pts(road.size());
        std::vector<int> colOf(road.size());
        for (size_t i = 0; i < road.size(); ++i) {
            const int row = static_cast<int>(i) / perRow, col = static_cast<int>(i) % perRow;
            const int k = row % 2 == 0 ? col : perRow - 1 - col;  // Schlange: jede zweite Reihe rueckwaerts
            pts[i] = ImVec2(roadX + margin + k * stepX, ry + r + 6 * s + row * rowH);
            colOf[i] = k;
        }
        // Linie: duenn und ruhig; geschaffte Strecke in Akzentfarbe
        auto segment = [&](size_t i, float thick, ImU32 col) {
            const ImVec2 a = pts[i], b = pts[i + 1];
            if (std::abs(a.y - b.y) < 1.0f) {
                odl->AddLine(a, b, col, thick);
            } else {
                const float dir = a.x > roadX + roadW * 0.5f ? 1.0f : -1.0f;  // Bogen nach aussen
                odl->AddBezierCubic(a, ImVec2(a.x + dir * margin * 1.25f, a.y), ImVec2(b.x + dir * margin * 1.25f, b.y), b, col,
                                    thick, 32);
            }
        };
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            const bool walked = road[i].done && road[i + 1].done;
            segment(i, (walked ? 4.0f : 2.0f) * s, Theme::u32(walked ? c.accent : c.textMuted, walked ? 1.0f : 0.45f));
        }
        // Stationen
        for (size_t i = 0; i < road.size(); ++i) {
            const Station& st = road[i];
            const bool cur = static_cast<int>(i) == current;
            const ImVec2 p = pts[i];
            const float rr = cur ? r * 1.2f : r;
            // Jede Beschriftung hoechstens so breit wie ihr Anteil der Reihe – nichts ueberlappt
            const float lw = std::min({stepX * 0.9f, roadW / perRow - 8 * s, 220 * s});
            float cx = p.x;  // Beschriftung: am Rand nach innen, damit der Bogen frei bleibt
            if (perRow > 2 && colOf[i] == 0) cx += lw * 0.18f;
            if (perRow > 2 && colOf[i] == perRow - 1) cx -= lw * 0.18f;
            cx = std::clamp(cx, roadX + lw * 0.5f, roadX + roadW - lw * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(cx - lw * 0.5f, p.y - rr));
            ImGui::PushID(3000 + static_cast<int>(i));
            const bool clicked = ImGui::InvisibleButton("##st", ImVec2(lw, rowH - 30 * s));
            const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
            ImGui::PopID();
            if (cur) {
                const float pulse = 0.5f + 0.5f * static_cast<float>(std::sin(ImGui::GetTime() * 3.0));
                odl->AddCircle(p, rr + 5 * s + pulse * 3 * s, Theme::u32(c.accent, 0.5f), 0, 2.0f * s);
            }
            const ImVec4 fill = st.done ? c.accent : cur ? c.highlight : c.bg;
            odl->AddCircleFilled(p, rr, Theme::u32(fill));
            odl->AddCircle(p, rr, Theme::u32(st.done || cur ? c.ink : hovered ? c.text : c.textMuted), 0, (hovered ? 2.5f : 1.5f) * s);
            const ImU32 ic = Theme::u32(st.done ? c.accentText : cur ? c.highlightText : hovered ? c.text : c.textMuted);
            Theme::glyphCentered(odl, theme_.body, rr * 0.95f, p, ic, st.done ? icon::check : *st.glyph);
            // Titel und Ziel darunter (hoechstens zwei Zeilen Titel)
            const ImVec2 ts = sf->CalcTextSizeA(14 * s, FLT_MAX, lw, st.title.c_str());
            odl->PushClipRect(ImVec2(cx - lw * 0.5f, p.y + rr), ImVec2(cx + lw * 0.5f, p.y + rowH - r - 10 * s), true);
            odl->AddText(sf, 14 * s, ImVec2(cx - std::min(ts.x, lw) * 0.5f, p.y + rr + 10 * s),
                         Theme::u32(st.done || cur || hovered ? c.text : c.textMuted), st.title.c_str(), nullptr, lw);
            const std::string sub = st.done ? std::string(tr("geschafft")) : st.goal;
            const ImVec2 gs = f->CalcTextSizeA(13 * s, FLT_MAX, 0.0f, sub.c_str());
            odl->AddText(f, 13 * s, ImVec2(cx - gs.x * 0.5f, p.y + rr + 16 * s + ts.y), Theme::u32(st.done ? c.qBest : c.textMuted),
                         sub.c_str());
            odl->PopClipRect();
            if (hovered) ImGui::SetTooltip("%s – %s", st.title.c_str(), st.done ? tr("nochmal üben") : tr("jetzt starten"));
            if (clicked && st.start) st.start();
        }
        ry = pts.empty() ? ry : pts.back().y + rowH - r;

        float bottom = std::max(ly, ry);
        if (!side) {  // Handy: Menue und Erfolge unter dem Weg
            float py = ry + gap;
            py = categories(pf.x0, pf.W, py);
            py = medals(pf.x0, pf.W, py);
            bottom = py;
        }
        pf.y = bottom;
        pageEnd(pf);
        return;
    }
    // Unterseite: zurueck zur Uebersicht
    ImGui::SetCursorScreenPos(ImVec2(pf.x0, y));
    if (ImGui::Button((std::string(icon::back) + "  " + tr("Übersicht")).c_str(), ImVec2(0, 36 * s))) practiceCat_ = -1;
    y += 36 * s + gap;

    // Karte: Symbol, Titel, Beschreibung, Kennzahl rechts oben; liefert true bei Klick
    auto card = [&](const char* id, const Icon& glyph, const char* title, const char* desc, const std::string& stat,
                    ImVec2 a, float h) {
        const ImVec2 b(a.x + cw, a.y + h);
        ImGui::SetCursorScreenPos(a);
        ImGui::SetNextItemAllowOverlap();  // Knoepfe auf der Karte (Rush-Modi) bekommen den Klick
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(cw, h));
        const bool hovered = ImGui::IsItemHovered();
        theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.surface);
        Theme::glyphCentered(dl, theme_.body, 28 * s, ImVec2(a.x + pad + 14 * s, a.y + pad + 14 * s), Theme::u32(c.accent), glyph);
        float statW = 0;
        if (!stat.empty()) {
            const ImVec2 ss = hf->CalcTextSizeA(22 * s, FLT_MAX, 0.0f, stat.c_str());
            dl->AddText(hf, 22 * s, ImVec2(b.x - pad - ss.x, a.y + pad + 2 * s), Theme::u32(c.text), stat.c_str());
            statW = ss.x + 10 * s;
        }
        dl->PushClipRect(a, ImVec2(b.x - pad - statW, b.y), true);
        dl->AddText(sf, 17 * s, ImVec2(a.x + pad + 40 * s, a.y + pad + 4 * s), Theme::u32(c.text), title);
        dl->PopClipRect();
        dl->AddText(f, 14 * s, ImVec2(a.x + pad, a.y + pad + 44 * s), Theme::u32(c.textMuted), desc, nullptr, cw - 2 * pad);
        return clicked;
    };
    // Ueberschriften braucht es auf den Unterseiten nicht mehr (der Kopf nennt die Kategorie)
    auto section = [&](const char* title) { (void)title; };

    // --- Aus deinen Partien: Aufgaben aus eigenen Fehlern und Eroeffnungen ---------------------------
    section(tr("Aus deinen Partien"));
    if (cat == 0) {
        const float h = (narrow_ ? 116 : 150) * s;
        const size_t due = duePuzzles(training_, static_cast<long long>(std::time(nullptr))).size();
        const ImVec2 a1(pf.x0, y), a2 = cols >= 2 ? ImVec2(pf.x0 + cw + gap, y) : ImVec2(pf.x0, y + h + gap);
        if (card("##mistakes", icon::training, tr("Deine Fehler"),
                 tr("Aufgaben aus deinen eigenen Partien – kommen wieder, bis sie sitzen."),
                 due > 0 ? std::to_string(due) : std::string(), a1, h)) {
            trainTab_ = 0;
            mode_ = Mode::Training;
            if (due > 0) startPuzzle();
        }
        if (card("##openings", icon::book, tr("Eröffnungen"), tr("Die ersten Züge bekannter Eröffnungen sicher spielen."),
                 std::string(), a2, h)) {
            trainTab_ = 1;
            mode_ = Mode::Training;
        }
        y += cols >= 2 ? h + gap : 2 * (h + gap);
    }

    // --- Taktik ---------------------------------------------------------------------------------
    section(tr("Taktik"));
    if (cat == 1) {
        const float h = (narrow_ ? 120 : 168) * s;  // Rush-Karte braucht Platz fuer die Modus-Knoepfe (unten)
        // Puzzle Rush mit drei Modi als Chips
        {
            const ImVec2 a(pf.x0, y);
            const std::string best = std::to_string(std::max({practiceValue("rushBest0"), practiceValue("rushBest1"),
                                                              practiceValue("rushBest2")}));
            const float rh = narrow_ ? 160 * s : h;
            card("##rush", icon::bolt, tr("Puzzle Rush"),
                 tr("So viele Aufgaben wie möglich, immer schwerer. Drei Fehler beenden den Lauf."), best, a, rh);
            float x = a.x + pad;
            for (int m = 0; m < 3; ++m) {
                const char* label = tr(kRushNames[m]);
                const std::string id = "##rushm" + std::to_string(m);
                if (chip(id.c_str(), label, false, ImVec2(x, a.y + rh - pad - 34 * s), 34 * s)) startRush(PracticeKind::Rush, m);
                x += chipWidth(label) + 8 * s;
            }
        }
        const float rushH = narrow_ ? 160 * s : h;
        const ImVec2 a2 = cols >= 2 ? ImVec2(pf.x0 + cw + gap, y) : ImVec2(pf.x0, y + rushH + gap);
        if (card("##streak", icon::fire, tr("Puzzle-Serie"),
                 tr("Ohne Uhr, aber ein Fehler beendet die Serie. Jede Aufgabe etwas schwerer."),
                 std::to_string(practiceValue("streakBest")), a2, h))
            startRush(PracticeKind::Streak, 0);
        const ImVec2 a3 = cols >= 3 ? ImVec2(pf.x0 + 2 * (cw + gap), y)
                          : cols == 2 ? ImVec2(pf.x0, y + h + gap)
                                      : ImVec2(pf.x0, y + rushH + gap + h + gap);
        if (card("##rated", icon::rating, tr("Bewertete Aufgaben"),
                 tr("Aufgaben passend zu deiner Aufgaben-Wertung. Gelöst: Wertung steigt, sonst sinkt sie."),
                 std::to_string(practiceValue("puzzleRating", 1000)), a3, h))
            startRush(PracticeKind::Rated, 0);
        y += cols >= 3 ? h + gap : cols == 2 ? 2 * (h + gap) : rushH + 2 * (h + gap) + gap;
        const std::string count = std::to_string(puzzleBank().size()) + tr(" Aufgaben in der Sammlung, mit Stockfish erzeugt");
        dl->AddText(f, 13.5f * s, ImVec2(pf.x0, y - gap + 4 * s), Theme::u32(c.textMuted), count.c_str(), nullptr, pf.W);
        y += f->CalcTextSizeA(13.5f * s, FLT_MAX, pf.W, count.c_str()).y;
    }

    // --- Brettblick und Werkzeuge ---------------------------------------------------------------
    section(tr("Brettblick und Werkzeuge"));
    if (cat == 2) {
        const float h = (narrow_ ? 116 : 150) * s;
        struct Tool {
            const char* id;
            const Icon* glyph;
            const char* title;
            const char* desc;
            std::string stat;
            PracticeKind kind;
        };
        const Tool tools[] = {
            {"##coords", &icon::grid, tr("Koordinaten"), tr("30 Sekunden: Finde das genannte Feld – oder benenne das markierte."),
             std::to_string(practiceValue("coordBest")), PracticeKind::Coordinates},
            {"##solo", &icon::category, tr("Solo-Schach"),
             tr("Jeder Zug muss schlagen. Räume ab, bis nur eine Figur übrig ist."),
             std::to_string(practiceValue("soloSolved")), PracticeKind::Solo},
            {"##editor", &icon::edit, tr("Brett-Editor"),
             tr("Stellung aufbauen, dann gegen einen Bot spielen oder analysieren."), "", PracticeKind::Editor},
            {"##clock", &icon::alarm, tr("Schachuhr"), tr("Für Partien am echten Brett: tippen, um die Uhr weiterzugeben."), "",
             PracticeKind::Clock},
        };
        for (int i = 0; i < 4; ++i) {
            const ImVec2 a(pf.x0 + (i % cols) * (cw + gap), y + (i / cols) * (h + gap));
            if (card(tools[i].id, *tools[i].glyph, tools[i].title, tools[i].desc, tools[i].stat, a, h)) {
                const PracticeKind k = tools[i].kind;
                if (k == PracticeKind::Editor) {
                    openEditor(game_.position());
                } else {
                    practice_ = PracticeSession{};
                    practice_.kind = k;
                    if (k == PracticeKind::Solo) startSolo(true);
                    if (k == PracticeKind::Clock) resetChessClock();
                }
            }
        }
        y += ((4 + cols - 1) / cols) * (h + gap);
    }

    // --- Endspiele ----------------------------------------------------------------------------------
    section(tr("Endspiele gegen die Engine"));
    if (cat == 3) {
        const auto& list = endgameLessons();
        const int ecols = narrow_ ? 2 : std::max(3, static_cast<int>((pf.W + gap) / (200 * s + gap)));
        const float ew = (pf.W - (ecols - 1) * gap) / ecols;
        const float board = ew - 20 * s;
        const float eh = 10 * s + board + 64 * s;
        for (size_t i = 0; i < list.size(); ++i) {
            const EndgameLesson& l = list[i];
            const ImVec2 a(pf.x0 + (i % ecols) * (ew + gap), y + (i / ecols) * (eh + gap)), b(a.x + ew, a.y + eh);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(static_cast<int>(i));
            const bool clicked = ImGui::InvisibleButton("##eg", ImVec2(ew, eh));
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.surface);
            drawMiniBoard(dl, fromFen(PieceRegistry::standard(), l.fen), ImVec2(a.x + 10 * s, a.y + 10 * s), board);
            const bool done = practiceValue("endgame" + std::to_string(i)) > 0;
            dl->PushClipRect(a, b, true);
            dl->AddText(sf, 14.5f * s, ImVec2(a.x + 10 * s, a.y + 18 * s + board), Theme::u32(c.text), tr(l.name), nullptr,
                        ew - 40 * s);
            dl->PopClipRect();
            const char* goal = l.goalWin ? tr("Gewinnen") : tr("Remis halten");
            dl->AddText(f, 13 * s, ImVec2(a.x + 10 * s, b.y - 24 * s), Theme::u32(c.textMuted), goal);
            if (done)
                Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2(b.x - 20 * s, b.y - 18 * s), Theme::u32(c.qBest),
                                     icon::check);
            if (clicked) startEndgame(i);
        }
        y += ((list.size() + ecols - 1) / ecols) * (eh + gap);
    }

    // --- Beruehmte Partien ------------------------------------------------------------------------
    section(tr("Berühmte Partien mitraten"));
    if (cat == 4) {
        const auto& list = masterGames();
        const float h = 118 * s;
        for (size_t i = 0; i < list.size(); ++i) {
            const MasterGame& g = list[i];
            const ImVec2 a(pf.x0 + (i % cols) * (cw + gap), y + (i / cols) * (h + gap)), b(a.x + cw, a.y + h);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(1000 + static_cast<int>(i));
            const bool clicked = ImGui::InvisibleButton("##mg", ImVec2(cw, h));
            const bool hovered = ImGui::IsItemHovered();
            ImGui::PopID();
            theme_.box(dl, a, b, hovered ? c.surfaceRaised : c.surface);
            dl->PushClipRect(a, b, true);
            dl->AddText(sf, 16.5f * s, ImVec2(a.x + pad, a.y + pad), Theme::u32(c.text), tr(g.name));
            dl->AddText(f, 14 * s, ImVec2(a.x + pad, a.y + pad + 26 * s), Theme::u32(c.text), g.players);
            dl->AddText(f, 13.5f * s, ImVec2(a.x + pad, a.y + pad + 48 * s), Theme::u32(c.textMuted),
                        (std::string(g.place) + "  ·  " + (g.youWhite ? tr("du spielst Weiß") : tr("du spielst Schwarz"))).c_str());
            dl->PopClipRect();
            const int miss = practiceValue("masterMiss" + std::to_string(i));
            if (miss > 0) {
                const std::string r = std::to_string(miss - 1) + tr(" Fehlversuche");
                const ImVec2 rs = f->CalcTextSizeA(13.5f * s, FLT_MAX, 0.0f, r.c_str());
                dl->AddText(f, 13.5f * s, ImVec2(b.x - pad - rs.x, b.y - pad - rs.y), Theme::u32(c.qBest), r.c_str());
            }
            if (clicked) startMasterGame(i);
        }
        y += ((list.size() + cols - 1) / cols) * (h + gap);
    }

    // --- Erfolge ------------------------------------------------------------------------------------
    if (cat == 5) {
        int have = 0;
        for (const Achievement& a : achievements()) have += practiceValue(std::string("ach:") + a.id) > 0 ? 1 : 0;
        const std::string title = std::string(tr("Erfolge")) + "  " + std::to_string(have) + " / " +
                                  std::to_string(achievements().size());
        section(title.c_str());
        const int acols = narrow_ ? 1 : pf.W > 1000 * s ? 3 : 2;
        const float aw = (pf.W - (acols - 1) * 10 * s) / acols, ah = 64 * s;
        const auto& list = achievements();
        for (size_t i = 0; i < list.size(); ++i) {
            const Achievement& ach = list[i];
            const bool got = practiceValue(std::string("ach:") + ach.id) > 0;
            const ImVec2 a(pf.x0 + (i % acols) * (aw + 10 * s), y + (i / acols) * (ah + 10 * s)), b(a.x + aw, a.y + ah);
            theme_.box(dl, a, b, got ? alpha(c.highlight, 0.55f) : c.surface, got ? 1.5f : 1.0f);
            Theme::glyphCentered(dl, theme_.body, 26 * s, ImVec2(a.x + 28 * s, a.y + ah * 0.5f),
                                 Theme::u32(got ? c.accent : c.textMuted), got ? icon::medal : icon::lock);
            dl->PushClipRect(a, b, true);
            dl->AddText(sf, 15 * s, ImVec2(a.x + 54 * s, a.y + 11 * s), Theme::u32(got ? c.text : c.textMuted), tr(ach.title));
            dl->AddText(f, 13 * s, ImVec2(a.x + 54 * s, a.y + 34 * s), Theme::u32(c.textMuted), tr(ach.desc));
            dl->PopClipRect();
        }
        y += ((list.size() + acols - 1) / acols) * (ah + 10 * s) + gap;
    }
    pf.y = y;
    pageEnd(pf);
}

// ===========================================================================
// Brett (Mitte bzw. oben am Handy)
// ===========================================================================

void GuiApp::drawPracticeBoard() {
    switch (practice_.kind) {
        case PracticeKind::Coordinates: drawCoordinates(); break;
        case PracticeKind::Solo: drawSolo(); break;
        case PracticeKind::Editor: drawEditor(); break;
        default:
            if (drill_) drawDrillBoard();
            break;
    }
}

void GuiApp::drawCoordinates() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PracticeSession& p = practice_;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = 34.0f * s, gap = 8.0f * s;
    const double now = ImGui::GetTime();
    static const Position empty(PieceRegistry::standard());
    BoardOverlay ov;
    ov.showCoordinates = false;  // darum geht es ja
    ov.showHints = ov.showDanger = ov.showCheck = ov.showTargetFrame = false;
    ov.allowAnnotations = false;
    board_.draw(empty, {}, false, p.asBlack, ov, theme_, ImVec2(origin.x, origin.y + barH + gap),
                ImVec2(avail.x, avail.y - 2 * (barH + gap)));
    const ImVec2 bmin = board_.boardMin(), bmax = board_.boardMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    const float cell = board_.cellSize();

    // Rueckmeldung: kurz gruen/rot
    if (p.flashSquare != NoSquare && now < p.flashUntil) {
        const ImVec2 a = board_.squareScreenMin(empty, p.flashSquare);
        dl->AddRectFilled(a, ImVec2(a.x + cell, a.y + cell), Theme::u32(p.flashGood ? c.qBest : c.qBlunder, 0.75f));
    }
    // Benennen: das gesuchte Feld markieren
    if (p.running && p.nameMode && p.target != NoSquare) {
        const ImVec2 a = board_.squareScreenMin(empty, p.target);
        theme_.box(dl, ImVec2(a.x + 3 * s, a.y + 3 * s), ImVec2(a.x + cell - 3 * s, a.y + cell - 3 * s), c.accent, 2.0f);
    }
    // Finden: Klick aufs Brett
    // Touch: das Fenster unter dem Finger kennt ImGui erst ein Bild spaeter - deshalb nach der Tipp-Position gehen
    if (p.running && !p.nameMode && !moreOpen_ && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Square sq = board_.squareAtScreen(empty, ImGui::GetIO().MouseClickedPos[ImGuiMouseButton_Left]);
        if (sq != NoSquare) {
            p.flashSquare = sq;
            p.flashGood = sq == p.target;
            p.flashUntil = now + 0.35;
            if (p.flashGood) {
                ++p.solved;
                nextCoordinate();
            } else {
                ++p.misses;
                playSound(Sound::Kind::Wrong);
            }
        }
    }

    // Oben: das gesuchte Feld gross, unten Zeit und Treffer
    std::string top;
    if (p.running) top = p.nameMode ? tr("Wie heißt das markierte Feld?") : squareName(empty, p.target);
    else top = p.over ? tr("Zeit um!") : tr("Bereit?");
    const float ts = p.running && !p.nameMode ? 30 * s : 21 * s;
    const ImVec2 tsz = hf->CalcTextSizeA(ts, FLT_MAX, 0.0f, top.c_str());
    dl->AddText(hf, ts, ImVec2((bmin.x + bmax.x - tsz.x) * 0.5f, bmin.y - gap - barH * 0.5f - tsz.y * 0.5f),
                Theme::u32(p.running ? c.accent : c.text), top.c_str());
    const std::string bottom = std::string(tr("Treffer: ")) + std::to_string(p.solved) +
                               (p.running ? "   " + clockText(static_cast<long long>((p.endsAt - now) * 1000)) : "");
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    const ImVec2 bsz = sf->CalcTextSizeA(18 * s, FLT_MAX, 0.0f, bottom.c_str());
    dl->AddText(sf, 18 * s, ImVec2(bmin.x, bmax.y + gap + barH * 0.5f - bsz.y * 0.5f), Theme::u32(c.text), bottom.c_str());
}

void GuiApp::drawSolo() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PracticeSession& p = practice_;
    if (!p.solo) startSolo(true);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = 34.0f * s, gap = 8.0f * s;
    const std::vector<Move> moves = p.over ? std::vector<Move>{} : soloMoves(*p.solo);
    BoardOverlay ov;
    ov.showCoordinates = settings_.coordinates;
    ov.showHints = true;
    ov.showDanger = ov.showCheck = false;
    ov.allowAnnotations = false;
    if (auto mv = board_.draw(*p.solo, moves, !p.over, false, ov, theme_, ImVec2(origin.x, origin.y + barH + gap),
                              ImVec2(avail.x, avail.y - 2 * (barH + gap)))) {
        Position& pos = *p.solo;
        pos.place(mv->to, pos.at(mv->from));
        pos.clear(mv->from);
        if (settings_.animations) board_.animate(*mv);
        playSound(Sound::Kind::Capture);
        int left = 0;
        for (Square sq = 0; sq < 64; ++sq) left += pos.at(sq).empty() ? 0 : 1;
        if (left == 1) {
            p.over = true;
            setPracticeValue("soloSolved", practiceValue("soloSolved") + 1);
            setPracticeValue("day:" + today(), practiceValue("day:" + today()) + 1);
            saveTraining();
            playSound(Sound::Kind::Correct);
        }
    }
    const ImVec2 bmin = board_.boardMin(), bmax = board_.boardMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    int left = 0;
    for (Square sq = 0; sq < 64; ++sq) left += p.solo->at(sq).empty() ? 0 : 1;
    const std::string title = tr("Solo-Schach");
    dl->AddText(hf, 21 * s, ImVec2(bmin.x, bmin.y - gap - barH * 0.5f - 12 * s), Theme::u32(c.text), title.c_str());
    std::string line;
    ImVec4 col = c.textMuted;
    if (p.over) line = tr("Geschafft – nur noch eine Figur!"), col = c.qBest;
    else if (moves.empty()) line = tr("Kein Schlagzug mehr – fang noch einmal an."), col = c.qMistake;
    else line = std::to_string(left) + tr(" Figuren – jeder Zug muss schlagen.");
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    const ImVec2 lsz = sf->CalcTextSizeA(17 * s, FLT_MAX, 0.0f, line.c_str());
    dl->AddText(sf, 17 * s, ImVec2(bmin.x, bmax.y + gap + barH * 0.5f - lsz.y * 0.5f), Theme::u32(col), line.c_str());
}

namespace {
const char* kEditorIds[6] = {"king", "queen", "rook", "bishop", "knight", "pawn"};
}

void GuiApp::drawEditor() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PracticeSession& p = practice_;
    if (!p.editor) p.editor = Game().position();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float barH = 34.0f * s, gap = 8.0f * s;
    BoardOverlay ov;
    ov.showCoordinates = true;
    ov.showHints = ov.showDanger = ov.showCheck = ov.showTargetFrame = false;
    ov.allowAnnotations = false;
    board_.draw(*p.editor, {}, false, flipped_, ov, theme_, ImVec2(origin.x, origin.y + barH + gap),
                ImVec2(avail.x, avail.y - 2 * (barH + gap)));
    const ImVec2 bmin = board_.boardMin(), bmax = board_.boardMax();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    // Klick setzt die gewaehlte Figur (gleiche Figur nochmal = weg), Rechtsklick radiert
    const bool left = ImGui::IsMouseClicked(ImGuiMouseButton_Left), right = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
    if ((left || right) && !moreOpen_) {
        const Square sq = board_.squareAtScreen(*p.editor, ImGui::GetIO().MouseClickedPos[right ? ImGuiMouseButton_Right : ImGuiMouseButton_Left]);
        if (sq != NoSquare) {
            Position& pos = *p.editor;
            if (right || p.editorTool == 0) {
                pos.clear(sq);
            } else {
                const auto reg = PieceRegistry::standard();
                const int t = p.editorTool - 1;
                const Color col = t < 6 ? Color::White : Color::Black;
                const PieceTypeId type = *pos.registry().findById(kEditorIds[t % 6]);
                const Piece np{type, col};
                if (pos.at(sq) == np) {
                    pos.clear(sq);
                } else {
                    // Koenig gibt es je Farbe nur einmal: alten entfernen
                    if (t % 6 == 0)
                        for (Square o = 0; o < 64; ++o)
                            if (pos.at(o) == np) pos.clear(o);
                    // Startfelder von Koenig und Tuermen behalten das Rochaderecht
                    const int r = pos.rankOf(sq), f = pos.fileOf(sq);
                    const bool home = (col == Color::White ? r == 0 : r == 7) &&
                                      ((t % 6 == 0 && f == 4) || (t % 6 == 2 && (f == 0 || f == 7)));
                    pos.place(sq, np, home);
                }
            }
        }
    }
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    dl->AddText(hf, 21 * s, ImVec2(bmin.x, bmin.y - gap - barH * 0.5f - 12 * s), Theme::u32(c.text), tr("Brett-Editor"));
    const char* help = tr("Figur wählen, aufs Feld tippen – nochmal tippen löscht.");
    dl->AddText(ImGui::GetFont(), 13 * s, ImVec2(bmin.x, bmax.y + gap + 2 * s), Theme::u32(c.textMuted), help, nullptr,
                bmax.x - bmin.x);
}

void GuiApp::drawChessClock() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PracticeSession& p = practice_;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 wp = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    const float barH = 64 * s;
    const float halfH = (size.y - barH) * 0.5f;
    // Zwei grosse Haelften: oben Spieler 0, unten Spieler 1. Tippen auf die eigene Haelfte gibt die Uhr weiter.
    for (int i = 0; i < 2; ++i) {
        const float y0 = wp.y + (i == 0 ? 0 : halfH + barH);
        const ImVec2 a(wp.x + 12 * s, y0 + 12 * s), b(wp.x + size.x - 12 * s, y0 + halfH - 12 * s);
        const bool running = p.clockRunning == i;
        const bool flagged = p.over && p.clockMs[i] <= 0;
        ImGui::SetCursorScreenPos(a);
        ImGui::PushID(i);
        const bool clicked = ImGui::InvisibleButton("##half", ImVec2(b.x - a.x, b.y - a.y));
        ImGui::PopID();
        theme_.box(dl, a, b, flagged ? c.qBlunder : running ? c.accent : c.surface, 2.0f);
        const std::string t = clockText(p.clockMs[i]);
        const float fs = std::min(110 * s, (b.x - a.x) / 4.2f);
        const ImVec2 ts = hf->CalcTextSizeA(fs, FLT_MAX, 0.0f, t.c_str());
        dl->AddText(hf, fs, ImVec2((a.x + b.x - ts.x) * 0.5f, (a.y + b.y - ts.y) * 0.5f),
                    Theme::u32(running || flagged ? c.accentText : c.text), t.c_str());
        const std::string mv = std::to_string(p.clockMoves[i]) + tr(" Züge");
        dl->AddText(ImGui::GetFont(), 15 * s, ImVec2(a.x + 16 * s, b.y - 30 * s),
                    Theme::u32(running || flagged ? c.accentText : c.textMuted), mv.c_str());
        // Wer gerade dran ist (oder zu Beginn: jeder), gibt mit einem Tipp an den anderen weiter
        if (clicked && !p.over && p.clockPaused < 0 && (p.clockRunning == i || p.clockRunning < 0)) {
            if (p.clockRunning == i) {
                p.clockMs[i] += static_cast<long long>(p.clockInc) * 1000;
                ++p.clockMoves[i];
            }
            p.clockRunning = 1 - i;
            p.clockLast = std::chrono::steady_clock::now();
            playSound(Sound::Kind::Move);
        }
    }
    // Mitte: Einstellungen, Pause, Neustart, Zurueck
    const float my = wp.y + halfH;
    float x = wp.x + 12 * s;
    const float bh = barH - 16 * s;
    ImGui::SetCursorScreenPos(ImVec2(x, my + 8 * s));
    if (ImGui::Button((std::string(icon::prev)).c_str(), ImVec2(bh, bh))) practice_.kind = PracticeKind::None;
    x += bh + 8 * s;
    const int presets[4][2] = {{1, 0}, {3, 2}, {5, 3}, {10, 5}};
    for (const auto& pr : presets) {
        char label[16];
        std::snprintf(label, sizeof(label), "%d+%d", pr[0], pr[1]);
        const bool sel = p.clockMinutes == pr[0] && p.clockInc == pr[1];
        const std::string id = std::string("##cp") + label;
        if (chip(id.c_str(), label, sel, ImVec2(x, my + 8 * s), bh)) {
            p.clockMinutes = pr[0];
            p.clockInc = pr[1];
            resetChessClock();
        }
        x += chipWidth(label) + 6 * s;
    }
    ImGui::SetCursorScreenPos(ImVec2(wp.x + size.x - 12 * s - 2 * bh - 8 * s, my + 8 * s));
    const bool paused = p.clockRunning < 0;
    ImGui::BeginDisabled(paused && p.clockPaused < 0);
    if (ImGui::Button(paused ? static_cast<const char*>(icon::start) : static_cast<const char*>(icon::pause), ImVec2(bh, bh))) {
        if (!paused) {
            p.clockPaused = p.clockRunning;  // merken, wer dran war
            p.clockRunning = -1;
        } else {
            p.clockRunning = p.clockPaused;
            p.clockPaused = -1;
            p.clockLast = std::chrono::steady_clock::now();
        }
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0, 8 * s);
    if (ImGui::Button(static_cast<const char*>(icon::refresh), ImVec2(bh, bh))) resetChessClock();
    (void)c;
}

// ===========================================================================
// Panel (rechts bzw. unter dem Brett)
// ===========================================================================

void GuiApp::panelPractice() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    PracticeSession& p = practice_;
    ImGui::BeginChild("##practice", ImVec2(0, 0), ImGuiChildFlags_None);
    ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const double now = ImGui::GetTime();
    const float fullW = ImGui::GetContentRegionAvail().x;
    const float x0 = ImGui::GetCursorScreenPos().x;  // linker Rand des Inhalts

    auto bigNumber = [&](const std::string& value, const char* label, const ImVec4& col) {
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        dl->AddText(hf, 40 * s, p0, Theme::u32(col), value.c_str());
        const float bw = hf->CalcTextSizeA(40 * s, FLT_MAX, 0.0f, value.c_str()).x;
        dl->AddText(theme_.strong, 17 * s, ImVec2(p0.x + bw + 12 * s, p0.y + 14 * s), Theme::u32(c.text), label);
        ImGui::Dummy(ImVec2(0, 52 * s));
    };
    auto backButton = [&]() {
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        if (ImGui::Button((std::string(icon::prev) + tr("  Zur Übersicht")).c_str())) {
            practice_.kind = PracticeKind::None;
            drill_.reset();
        }
        ImGui::PopStyleColor();
    };

    switch (p.kind) {
        case PracticeKind::Rush:
        case PracticeKind::Streak: {
            const bool rush = p.kind == PracticeKind::Rush;
            ImGui::TextColored(c.textMuted, "%s", rush ? (std::string(tr("Puzzle Rush")) + " – " + tr(kRushNames[p.rushMode])).c_str()
                                                     : tr("Puzzle-Serie"));
            bigNumber(std::to_string(p.solved), tr("gelöst"), p.over ? c.text : c.accent);
            if (rush) {
                // Zeit und drei Leben
                if (p.endsAt > 0) {
                    const long long left = p.over ? 0 : static_cast<long long>((p.endsAt - now) * 1000);
                    ImGui::PushFont(theme_.strong, 22.0f);
                    ImGui::TextColored(left < 20000 && !p.over ? c.qBlunder : c.text, "%s", clockText(left).c_str());
                    ImGui::PopFont();
                }
                const ImVec2 l0 = ImGui::GetCursorScreenPos();
                for (int i = 0; i < 3; ++i)
                    Theme::glyphCentered(dl, theme_.body, 24 * s, ImVec2(l0.x + 12 * s + i * 30 * s, l0.y + 12 * s),
                                         Theme::u32(i < p.misses ? c.qBlunder : c.border), icon::close);
                ImGui::Dummy(ImVec2(0, 30 * s));
            }
            // Verlauf als Kaestchen
            {
                const ImVec2 h0 = ImGui::GetCursorScreenPos();
                const float sq = 18 * s;
                const int perRow = std::max(1, static_cast<int>(fullW / (sq + 4 * s)));
                for (size_t i = 0; i < p.history.size(); ++i) {
                    const ImVec2 a(h0.x + (i % perRow) * (sq + 4 * s), h0.y + (i / perRow) * (sq + 4 * s));
                    theme_.box(dl, a, ImVec2(a.x + sq, a.y + sq), p.history[i].second ? c.qBest : c.qBlunder, 1.0f);
                }
                const int rows = static_cast<int>((p.history.size() + perRow - 1) / perRow);
                ImGui::Dummy(ImVec2(0, rows * (sq + 4 * s) + 6 * s));
            }
            const int best = rush ? practiceValue("rushBest" + std::to_string(p.rushMode)) : practiceValue("streakBest");
            ImGui::TextColored(c.textMuted, "%s %d", tr("Bestwert:"), best);
            if (p.over) {
                ImGui::Dummy(ImVec2(0, 6 * s));
                ImGui::PushFont(theme_.strong, 0.0f);
                ImGui::TextColored(p.newBest ? c.qBest : c.text, "%s",
                                   p.newBest ? tr("Neuer Bestwert!") : tr("Lauf beendet."));
                if (primaryButton((std::string(icon::replay) + tr("  Nochmal")).c_str(), ImVec2(-FLT_MIN, 46 * s)))
                    startRush(p.kind, p.rushMode);
                ImGui::PopFont();
            } else if (drill_ && !drill_->done) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                if (ImGui::Button((std::string(icon::stop) + tr("  Beenden")).c_str())) endPracticeRun();
                ImGui::PopStyleColor();
            }
            break;
        }
        case PracticeKind::Rated: {
            const int rating = practiceValue("puzzleRating", 1000);
            bigNumber(std::to_string(rating), tr("Aufgaben-Wertung"), c.accent);
            if (p.lastDelta != 0 && drill_ && drill_->done)
                ImGui::TextColored(p.lastDelta > 0 ? c.qBest : c.qBlunder, "%s%d", p.lastDelta > 0 ? "+" : "", p.lastDelta);
            if (drill_ && drill_->bank >= 0) {
                const BankPuzzle& b = puzzleBank()[static_cast<size_t>(drill_->bank)];
                ImGui::TextColored(c.textMuted, "%s %d", tr("Schwierigkeit:"), b.rating);
            }
            ImGui::TextColored(c.textMuted, "%s %d / %d", tr("Heute gelöst / verfehlt:"), p.solved, p.misses);
            ImGui::Dummy(ImVec2(0, 6 * s));
            if (drill_ && drill_->done) {
                ImGui::PushFont(theme_.strong, 0.0f);
                if (primaryButton((std::string(icon::next) + tr("  Nächste Aufgabe")).c_str(), ImVec2(-FLT_MIN, 46 * s)))
                    nextPracticePuzzle();
                ImGui::PopFont();
            }
            break;
        }
        case PracticeKind::Retry: {
            const int n = static_cast<int>(p.retry.size());
            const std::string prog = std::to_string(std::min(p.retryIndex + 1, n)) + " / " + std::to_string(n);
            bigNumber(prog, tr("Fehler aus deiner Partie"), c.accent);
            if (drill_) {
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(drill_->subtitle.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::Dummy(ImVec2(0, 6 * s));
            if (p.over) {
                ImGui::TextColored(c.qBest, "%s %d / %d", tr("Geschafft. Beim ersten Versuch richtig:"), p.solved, n);
            } else if (drill_ && drill_->done) {
                ImGui::PushFont(theme_.strong, 0.0f);
                if (primaryButton((std::string(icon::next) + tr("  Weiter")).c_str(), ImVec2(-FLT_MIN, 46 * s)))
                    nextPracticePuzzle();
                ImGui::PopFont();
            } else if (drill_) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
                if (ImGui::Button((std::string(icon::visibility) + tr("  Lösung zeigen")).c_str())) {
                    drill_->revealed = true;
                    drill_->mistakes = std::max(drill_->mistakes, 1);
                }
                ImGui::PopStyleColor();
            }
            break;
        }
        case PracticeKind::Master: {
            if (!drill_ || drill_->master < 0) break;
            const MasterGame& g = masterGames()[static_cast<size_t>(drill_->master)];
            ImGui::PushFont(theme_.strong, 0.0f);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(g.players);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            ImGui::TextColored(c.textMuted, "%s", g.place);
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(tr(g.note));
            ImGui::PopTextWrapPos();
            ImGui::Dummy(ImVec2(0, 4 * s));
            ImGui::TextColored(drill_->mistakes ? c.qMistake : c.textMuted, "%s %d", tr("Fehlversuche:"), drill_->mistakes);
            // bisherige Zuege
            std::string seen;
            Position walk = drill_->start;
            for (int i = 0; i < drill_->index; ++i) {
                const Move& m = drill_->line[static_cast<size_t>(i)];
                if (walk.sideToMove() == Color::White) seen += std::to_string(walk.fullmoveNumber()) + ". ";
                seen += figurine(toSan(walk, m)) + " ";
                walk.makeMove(m);
            }
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(c.textMuted, "%s", seen.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Dummy(ImVec2(0, 4 * s));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            if (drill_->done) {
                if (ImGui::Button((std::string(icon::replay) + tr("  Nochmal")).c_str())) startMasterGame(static_cast<size_t>(drill_->master));
            } else if (ImGui::Button((std::string(icon::visibility) + tr("  Zug zeigen")).c_str())) {
                drill_->revealed = true;
                ++drill_->mistakes;
            }
            ImGui::PopStyleColor();
            break;
        }
        case PracticeKind::Coordinates: {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(c.textMuted, "%s", tr("Brettblick: Felder ohne Beschriftung finden."));
            ImGui::PopTextWrapPos();
            ImGui::BeginDisabled(p.running);
            const char* modes[2] = {tr("Feld finden"), tr("Feld benennen")};
            float x = ImGui::GetCursorScreenPos().x;
            const float y = ImGui::GetCursorScreenPos().y;
            for (int i = 0; i < 2; ++i) {
                const std::string id = "##cm" + std::to_string(i);
                if (chip(id.c_str(), modes[i], p.nameMode == (i == 1), ImVec2(x, y), 34 * s)) p.nameMode = i == 1;
                x += chipWidth(modes[i]) + 8 * s;
            }
            const char* sides[2] = {tr("Weiß unten"), tr("Schwarz unten")};
            x = x0;
            const float y2 = y + 42 * s;
            for (int i = 0; i < 2; ++i) {
                const std::string id = "##cs" + std::to_string(i);
                if (chip(id.c_str(), sides[i], p.asBlack == (i == 1), ImVec2(x, y2), 34 * s)) p.asBlack = i == 1;
                x += chipWidth(sides[i]) + 8 * s;
            }
            ImGui::SetCursorScreenPos(ImVec2(x0, y2 + 44 * s));
            ImGui::EndDisabled();
            if (p.running && p.nameMode) {
                // vier Antworten
                static const Position empty(PieceRegistry::standard());
                const float bw = (ImGui::GetContentRegionAvail().x - 8 * s) / 2;
                for (size_t i = 0; i < p.choices.size(); ++i) {
                    if (i % 2) ImGui::SameLine(0, 8 * s);
                    const std::string label = squareName(empty, p.choices[i]) + "##ch" + std::to_string(i);
                    ImGui::PushFont(theme_.strong, 20.0f);
                    if (ImGui::Button(label.c_str(), ImVec2(bw, 50 * s))) {
                        p.flashSquare = p.target;
                        p.flashGood = p.choices[i] == p.target;
                        p.flashUntil = now + 0.35;
                        if (p.flashGood) {
                            ++p.solved;
                        } else {
                            ++p.misses;
                            playSound(Sound::Kind::Wrong);
                        }
                        nextCoordinate();
                    }
                    ImGui::PopFont();
                }
            } else if (!p.running) {
                ImGui::PushFont(theme_.strong, 0.0f);
                if (primaryButton((std::string(icon::start) + tr("  Start (30 Sekunden)")).c_str(), ImVec2(-FLT_MIN, 46 * s)))
                    startCoordinates();
                ImGui::PopFont();
                if (p.over)
                    ImGui::TextColored(p.newBest ? c.qBest : c.text, "%s %d%s", tr("Treffer:"), p.solved,
                                       p.newBest ? tr("  – neuer Bestwert!") : "");
            }
            ImGui::TextColored(c.textMuted, "%s %d", tr("Bestwert:"), practiceValue(p.nameMode ? "coordNameBest" : "coordBest"));
            break;
        }
        case PracticeKind::Solo: {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(c.textMuted, "%s",
                               tr("Alle Figuren gehören dir. Jeder Zug muss eine andere Figur schlagen – am Ende soll genau eine übrig bleiben. Bauern schlagen schräg nach oben."));
            ImGui::PopTextWrapPos();
            const int sizes[4] = {4, 5, 6, 8};
            float x = ImGui::GetCursorScreenPos().x;
            const float y = ImGui::GetCursorScreenPos().y + 4 * s;
            for (int n : sizes) {
                char label[24];
                std::snprintf(label, sizeof(label), tr("%d Figuren"), n);
                const std::string id = "##sp" + std::to_string(n);
                if (chip(id.c_str(), label, p.soloPieces == n, ImVec2(x, y), 34 * s)) {
                    p.soloPieces = n;
                    startSolo(true);
                }
                x += chipWidth(label) + 6 * s;
                if (x > x0 + fullW - 60 * s) break;
            }
            ImGui::SetCursorScreenPos(ImVec2(x0, y + 44 * s));
            ImGui::PushFont(theme_.strong, 0.0f);
            if (primaryButton((std::string(icon::casino) + tr("  Neues Rätsel")).c_str(), ImVec2(-FLT_MIN, 44 * s))) startSolo(true);
            ImGui::PopFont();
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            if (ImGui::Button((std::string(icon::replay) + tr("  Von vorn")).c_str())) startSolo(false);
            ImGui::PopStyleColor();
            ImGui::TextColored(c.textMuted, "%s %d", tr("Gelöst:"), practiceValue("soloSolved"));
            break;
        }
        case PracticeKind::Editor: {
            if (!p.editor) break;
            // Werkzeuge: Radierer + 12 Figuren
            const auto reg = PieceRegistry::standard();
            const float cell = std::min(44 * s, (fullW - 6 * 4 * s) / 7);
            for (int row = 0; row < 2; ++row) {
                const ImVec2 r0 = ImGui::GetCursorScreenPos();
                for (int i = 0; i < 7; ++i) {
                    const int tool = i == 0 ? (row == 0 ? 0 : -1) : 1 + row * 6 + (i - 1);
                    if (tool < 0) continue;
                    const ImVec2 a(r0.x + i * (cell + 4 * s), r0.y), b(a.x + cell, a.y + cell);
                    ImGui::SetCursorScreenPos(a);
                    ImGui::PushID(tool);
                    if (ImGui::InvisibleButton("##tool", ImVec2(cell, cell))) p.editorTool = tool;
                    ImGui::PopID();
                    theme_.box(dl, a, b, p.editorTool == tool ? c.accent : c.surface, p.editorTool == tool ? 2.0f : 1.0f);
                    if (tool == 0) {
                        Theme::glyphCentered(dl, theme_.body, 22 * s, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f),
                                             Theme::u32(c.text), icon::deleteOutline);
                    } else {
                        const int t = tool - 1;
                        const PieceType& pt = reg->get(*reg->findById(kEditorIds[t % 6]));
                        BoardView::drawPiece(dl, theme_, pt, t < 6 ? Color::White : Color::Black,
                                             ImVec2((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f), cell);
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + cell + 4 * s));
            }
            ImGui::Dummy(ImVec2(0, 4 * s));
            // Seite am Zug
            const char* sides[2] = {tr("Weiß am Zug"), tr("Schwarz am Zug")};
            float x = ImGui::GetCursorScreenPos().x;
            const float y = ImGui::GetCursorScreenPos().y;
            for (int i = 0; i < 2; ++i) {
                const std::string id = "##es" + std::to_string(i);
                const Color col = i == 0 ? Color::White : Color::Black;
                if (chip(id.c_str(), sides[i], p.editor->sideToMove() == col, ImVec2(x, y), 32 * s)) p.editor->setSideToMove(col);
                x += chipWidth(sides[i]) + 8 * s;
            }
            ImGui::SetCursorScreenPos(ImVec2(x0, y + 40 * s));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
            if (ImGui::Button((std::string(icon::refresh) + tr("  Grundstellung")).c_str())) p.editor = Game().position();
            ImGui::SameLine();
            if (ImGui::Button((std::string(icon::clear) + tr("  Leeren")).c_str())) {
                for (Square sq = 0; sq < 64; ++sq) p.editor->clear(sq);
            }
            ImGui::SameLine();
            if (ImGui::Button(static_cast<const char*>(icon::flip))) flipped_ = !flipped_;
            ImGui::PopStyleColor();

            // Gueltig? Je ein Koenig, die Seite, die nicht am Zug ist, steht nicht im Schach, keine Bauern am Rand
            std::string problem;
            {
                Position& pos = *p.editor;
                int kings[2] = {0, 0};
                for (Square sq = 0; sq < 64; ++sq) {
                    const Piece& pc = pos.at(sq);
                    if (pc.empty()) continue;
                    const std::string& id = pos.registry().get(pc.type).id;
                    if (id == "king") ++kings[pc.color == Color::White ? 0 : 1];
                    if (id == "pawn" && (pos.rankOf(sq) == 0 || pos.rankOf(sq) == 7)) problem = tr("Bauern dürfen nicht auf der ersten oder letzten Reihe stehen.");
                }
                if (kings[0] != 1 || kings[1] != 1) problem = tr("Jede Seite braucht genau einen König.");
                else if (problem.empty() && pos.inCheck(opposite(pos.sideToMove())))
                    problem = tr("Die Seite, die nicht am Zug ist, darf nicht im Schach stehen.");
            }
            const std::string fen = toFen(*p.editor);
            ImGui::SetNextItemWidth(-FLT_MIN);
            char buf[128];
            std::snprintf(buf, sizeof(buf), "%s", fen.c_str());
            if (ImGui::InputText("##editorfen", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                try {
                    p.editor = fromFen(PieceRegistry::standard(), buf);
                } catch (const std::exception&) {
                    setStatus(tr("FEN ungültig"));
                }
            }
            if (!problem.empty()) {
                ImGui::PushTextWrapPos(0);
                ImGui::TextColored(c.qMistake, "%s", problem.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::BeginDisabled(!problem.empty());
            ImGui::PushFont(theme_.strong, 0.0f);
            const float hw = (fullW - 8 * s) / 2;
            const bool hasBot = selectedProfile_ >= 0 && selectedProfile_ < static_cast<int>(profiles_.size());
            if (primaryButton((std::string(icon::bot) + "  " + (hasBot ? tr("Gegen Bot") : tr("Spielen"))).c_str(), ImVec2(hw, 44 * s))) {
                colorChoice_ = p.editor->sideToMove() == Color::White ? 0 : 1;
                loadFen(fen);
                mode_ = Mode::Play;
                playTab_ = 1;
            }
            ImGui::SameLine(0, 8 * s);
            if (ImGui::Button((std::string(icon::analysis) + tr("  Analysieren")).c_str(), ImVec2(hw, 44 * s))) {
                const int keep = selectedProfile_;
                selectedProfile_ = -1;  // zu zweit, damit kein Bot zieht
                loadFen(fen);
                selectedProfile_ = keep;
                mode_ = Mode::Analysis;
            }
            ImGui::PopFont();
            ImGui::EndDisabled();
            break;
        }
        default: break;
    }
    ImGui::Dummy(ImVec2(0, 8 * s));
    backButton();
    touchScroll();
    ImGui::EndChild();
}

}  // namespace chess::ui
