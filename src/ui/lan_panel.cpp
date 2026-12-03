// Spielen im selben WLAN: Seite "WLAN", Gastgeber- und Gast-Logik, Anfragen.
// Netzwerk siehe net/lan.hpp; die Browser-Seite fuer Gaeste ohne App siehe net/web_page.cpp.

#include "ui/gui_app.hpp"
#include "ui/i18n.hpp"

#include "app/environment.hpp"
#include "core/fen.hpp"
#include "core/notation.hpp"
#include "net/socket.hpp"
#include "net/web_page.hpp"
#include "ui/gui_internal.hpp"
#include "ui/icons.hpp"
#include "util/json.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <random>
#include <sstream>

namespace chess::ui {

using detail::kTimePresetCount;
using detail::kTimePresets;
using detail::TimePreset;

namespace {

std::string colorChar(Color c) { return c == Color::White ? "w" : "b"; }

const char* glyphFor(const std::string& id) {
    if (id == "king") return "♚";
    if (id == "queen") return "♛";
    if (id == "rook") return "♜";
    if (id == "bishop") return "♝";
    if (id == "knight") return "♞";
    if (id == "pawn") return "♟";
    return nullptr;
}

std::string tcString(const TimeControl& tc) { return std::to_string(tc.baseMs) + "+" + std::to_string(tc.incrementMs); }

TimeControl parseTc(const std::string& s) {
    TimeControl tc;
    const size_t plus = s.find('+');
    tc.baseMs = std::max(0, std::atoi(s.c_str()));
    tc.incrementMs = plus == std::string::npos ? 0 : std::max(0, std::atoi(s.c_str() + plus + 1));
    return tc;
}

std::string q(const std::string& s) { return "\"" + net::jsonEscape(s) + "\""; }

std::string resultText(GameResult r) {
    switch (r) {
        case GameResult::WhiteWins: return "1-0";
        case GameResult::BlackWins: return "0-1";
        case GameResult::Draw: return "1/2-1/2";
        default: return "";
    }
}

}  // namespace

// ===========================================================================
// Identitaet und Freunde (wlan.json)
// ===========================================================================

void GuiApp::lanLoad() {
    if (lanLoaded_) return;
    lanLoaded_ = true;
    bool visible = false;
    std::ifstream in(env::lanFile(), std::ios::binary);
    if (in) {
        std::stringstream ss;
        ss << in.rdbuf();
        if (auto v = json::parse(ss.str()); v && v->isObject()) {
            lanId_ = v->getString("id", "");
            lanName_ = v->getString("name", "");
            visible = v->getBool("visible", false);
            if (const json::Value* f = v->find("friends"); f && f->isArray())
                for (const json::Value& e : f->asArray())
                    if (e.isObject() && !e.getString("id", "").empty())
                        lanFriends_.push_back({e.getString("id", ""), e.getString("name", "?")});
        }
    }
    bool dirty = false;
    if (sandbox_) lanId_.clear();  // Testlaeufe: jede Instanz eine eigene Kennung (sonst sehen sich zwei nicht)
    if (lanId_.empty()) {
        lanId_ = net::LanService::randomCode(12);
        dirty = true;
    }
    if (lanName_.empty()) {
        const auto user = env::variable("USERNAME");
        lanName_ = user && !user->empty() ? *user : std::string(tr("Spieler ")) + std::to_string(100 + std::random_device{}() % 900);
        dirty = true;
    }
    std::snprintf(lanNameBuf_, sizeof(lanNameBuf_), "%s", lanName_.c_str());
    if (dirty) lanSave();
    if (visible && !sandbox_) lanEnsureStarted();
}

void GuiApp::lanSave() {
    if (sandbox_) return;
    std::string s = "{\n  \"id\": " + q(lanId_) + ",\n  \"name\": " + q(lanName_) + ",\n  \"visible\": " +
                    (lan_.running() ? "true" : "false") + ",\n  \"friends\": [";
    for (size_t i = 0; i < lanFriends_.size(); ++i)
        s += std::string(i ? "," : "") + "\n    {\"id\": " + q(lanFriends_[i].id) + ", \"name\": " + q(lanFriends_[i].name) + "}";
    s += lanFriends_.empty() ? "]\n}\n" : "\n  ]\n}\n";
    std::ofstream out(env::lanFile(), std::ios::binary);
    out << s;
}

void GuiApp::lanEnsureStarted() {
    lanLoad();
    if (lan_.running()) return;
    if (!lan_.start(lanId_, lanName_, net::guestWebPage())) {
        setStatus(tr("WLAN-Spiel konnte nicht starten (kein freier Port)"));
        return;
    }
    lanSave();
}

bool GuiApp::lanIsFriend(const std::string& id) const {
    return std::any_of(lanFriends_.begin(), lanFriends_.end(), [&](const LanFriend& f) { return f.id == id; });
}

// ===========================================================================
// Ablauf
// ===========================================================================

void GuiApp::lanTick() {
    if (!lan_.running()) return;
    for (const net::LanEvent& e : lan_.takeEvents()) lanHandle(e);
    lan_.setBusy(lanActive() && !game_.outcome().over());
    if (!lanAutoChallenge_.empty() && !lanActive())  // Tests: herausfordern, sobald der andere auftaucht
        for (const net::LanPeer& p : lan_.peers())
            if (p.name == lanAutoChallenge_) {
                lan_.challenge(p, "300000+0", "w");
                lanAutoChallenge_.clear();
                break;
            }

    // Gastgeber: Stand veroeffentlichen, wenn er sich geaendert hat (und jede Sekunde fuer die Uhr)
    if (lanGame_.role == 1) {
        const double t = ImGui::GetTime();
        const bool clockRuns = clock_.control().enabled() && game_.ply() > 0 && !game_.outcome().over();
        if (t - lanGame_.publishedAt > (clockRuns ? 1.0 : 3.0) || lanGame_.publishedAt < 0) {
            const std::string s = lanStateJson(false);
            if (s != lanGame_.lastPublished || clockRuns) {
                lan_.publish(s, colorChar(lanGame_.remote), lanGame_.browserGuest ? std::string() : lanStateJson(true));
                lanGame_.lastPublished = s;
            }
            lanGame_.publishedAt = t;
        }
    }
}

void GuiApp::lanHandle(const net::LanEvent& e) {
    using K = net::LanEvent::Kind;
    const net::LanPeer peer{e.id, e.name, e.ip, e.port, false, 0};
    auto arg = [&](const char* k) {
        const auto it = e.args.find(k);
        return it == e.args.end() ? std::string() : it->second;
    };
    auto inInbox = [&](K kind) {
        return std::any_of(lanInbox_.begin(), lanInbox_.end(), [&](const net::LanEvent& x) { return x.kind == kind && x.id == e.id; });
    };
    switch (e.kind) {
        case K::FriendRequest:
            if (lanIsFriend(e.id)) {
                lan_.acceptFriend(peer);  // kennen wir schon (z. B. nach Neuinstallation drueben)
            } else if (!inInbox(K::FriendRequest)) {
                lanInbox_.push_back(e);
                playSound(Sound::Kind::Correct);
            }
            break;
        case K::FriendAccepted:
            if (!lanIsFriend(e.id)) {
                lanFriends_.push_back({e.id, e.name});
                lanSave();
            }
            setStatus(e.name + tr(" ist jetzt dein Freund"));
            break;
        case K::Challenge:
            if (lanAutoAccept_) {  // Tests
                lan_.answerChallenge(peer, true);
                break;
            }
            if (!inInbox(K::Challenge)) {
                lanInbox_.push_back(e);
                playSound(Sound::Kind::Correct);
            }
            break;
        case K::ChallengeAccepted: {
            const std::string mine = arg("color");
            Color guest = mine == "w" ? Color::Black : mine == "b" ? Color::White
                                                                    : (std::random_device{}() % 2 ? Color::White : Color::Black);
            lanHostGame(arg("code"), arg("token"), e.id, guest, e.name, e.id, parseTc(arg("tc")), false);
            setStatus(e.name + tr(" nimmt an – los geht's"));
            break;
        }
        case K::ChallengeDeclined: setStatus(e.name + tr(" lehnt ab")); break;
        case K::ChallengeFailed: setStatus(e.name + tr(" ist gerade nicht erreichbar")); break;
        case K::Joined:
            if (lanActive()) lanEnd();
            lanGame_ = LanGame{};
            lanGame_.role = 2;
            lanGame_.peerName = e.name;
            lanGame_.peerId = e.id;
            setStatus(tr("Verbinde mit ") + e.name + " …");
            break;
        case K::GuestJoined:
            if (lanGame_.role == 1) {
                lanGame_.guestJoined = true;
                if (mode_ == Mode::Lan) {
                    mode_ = Mode::Play;
                    playTab_ = 1;
                }
                setStatus(tr("Dein Gast ist da"));
                playSound(Sound::Kind::Correct);
            }
            break;
        case K::Move: {
            if (lanGame_.role != 1 || game_.outcome().over() || !lanRemoteToMove()) break;
            if (std::atoi(arg("ply").c_str()) != game_.ply()) break;
            const std::string want = arg("m");
            const Position& pos = game_.position();
            for (const Move& lm : game_.legalMoves())
                if (toUci(pos, lm) == want) {
                    commitMove(lm);
                    view_ = -1;
                    lanGame_.drawFrom.clear();
                    lanGame_.publishedAt = -100;  // sofort weitergeben
                    break;
                }
            break;
        }
        case K::Resign:
            if (lanGame_.role == 1 && !game_.outcome().over()) {
                const Color loser = lanGame_.remote;
                game_.setResult({loser == Color::White ? GameResult::BlackWins : GameResult::WhiteWins,
                                 lanGame_.peerName + tr(" gibt auf")});
                view_ = -1;
                lanGame_.publishedAt = -100;
            }
            break;
        case K::Draw: {
            if (lanGame_.role != 1 || game_.outcome().over()) break;
            const std::string a = arg("a"), mine = colorChar(opposite(lanGame_.remote));
            if (a == "offer") {
                lanGame_.drawFrom = colorChar(lanGame_.remote);
                setStatus(lanGame_.peerName + tr(" bietet Remis an"));
            } else if (a == "accept" && lanGame_.drawFrom == mine) {
                game_.setResult({GameResult::Draw, tr("Remis vereinbart")});
                view_ = -1;
            } else if (a == "decline" && lanGame_.drawFrom == mine) {
                lanGame_.drawFrom.clear();
                setStatus(lanGame_.peerName + tr(" lehnt das Remis ab"));
            }
            lanGame_.publishedAt = -100;
            break;
        }
        case K::Pick: {
            const auto it = e.args.find("a");
            if (lanReceivePick(it == e.args.end() ? std::string() : it->second))
                setStatus(lanGame_.peerName + tr(" hat gewählt"));
            break;
        }
        case K::Rematch:
            if (lanGame_.role == 1 && game_.outcome().over()) {
                lanGame_.rematchAsked = true;
                setStatus(lanGame_.peerName + tr(" möchte eine Revanche"));
            }
            break;
        case K::RemoteState:
            if (lanGame_.role == 2) lanApplyRemote(e.data);
            break;
        case K::RemoteLost:
            if (lanGame_.role == 2) {
                lanGame_.lost = true;
                setStatus(tr("Keine Verbindung zum Gastgeber"));
            }
            break;
    }
}

void GuiApp::lanHostGame(const std::string& code, const std::string& token, const std::string& reservedFor,
                         Color guestColor, const std::string& peerName, const std::string& peerId, TimeControl tc,
                         bool browser) {
    lanEnsureStarted();
    if (lanActive()) lanEnd();
    const int keepProfile = selectedProfile_;
    selectedProfile_ = -1;  // kein Bot
    lanStarting_ = true;
    startNewGame();
    lanStarting_ = false;
    selectedProfile_ = keepProfile;
    clock_ = Clock(tc);
    lanGame_ = LanGame{};
    lanGame_.role = 1;
    lanGame_.remote = guestColor;
    lanGame_.peerName = peerName;
    lanGame_.peerId = peerId;
    lanGame_.browserGuest = browser;
    lanGame_.guestJoined = !browser;
    lanGame_.tc = tc;
    if (pluginGame_) lanGame_.plugins = settings_.plugins;
    lanGame_.gid = code + "-" + std::to_string(generation_);
    lan_.host(code, token, reservedFor);
    flipped_ = guestColor == Color::White;
    // Handy: auf das Brett erst, wenn der Gast da ist – vorher braucht der QR-Code den Platz
    mode_ = browser && narrow_ ? Mode::Lan : Mode::Play;
    if (mode_ == Mode::Lan) pageScroll_ = 0;  // nach oben zur Einladung
    beginSecretPick();
    playTab_ = 1;
}

void GuiApp::lanRematch() {
    if (lanGame_.role != 1) return;
    LanGame keep = lanGame_;
    const int keepProfile = selectedProfile_;
    selectedProfile_ = -1;
    lanStarting_ = true;
    startNewGame();  // gleicher Code, gleicher Gast; die Seite des Gastes merkt die neue Partie an der gid
    lanStarting_ = false;
    selectedProfile_ = keepProfile;
    clock_ = Clock(keep.tc);
    lanGame_ = LanGame{};
    lanGame_.role = 1;
    lanGame_.remote = opposite(keep.remote);  // Farben tauschen
    lanGame_.peerName = keep.peerName;
    lanGame_.peerId = keep.peerId;
    lanGame_.browserGuest = keep.browserGuest;
    lanGame_.guestJoined = true;
    lanGame_.tc = keep.tc;
    if (pluginGame_) lanGame_.plugins = settings_.plugins;
    const std::string code = keep.gid.substr(0, keep.gid.find('-'));
    lanGame_.gid = code + "-" + std::to_string(generation_);
    flipped_ = lanGame_.remote == Color::White;
    playTab_ = 1;
    beginSecretPick();
}

void GuiApp::lanEnd() {
    if (lanGame_.role == 1) lan_.stopHosting();
    if (lanGame_.role == 2) {
        if (!game_.outcome().over() && game_.ply() > 0) lan_.sendAction("resign");
        lan_.leave();
    }
    lanGame_ = LanGame{};
    lan_.setBusy(false);
}

void GuiApp::lanAfterLocalMove() {
    if (lanGame_.role == 2 && game_.ply() > 0) {
        const int ply = game_.ply() - 1;
        lan_.sendMove(ply, toUci(game_.positionAt(ply), game_.moves().back()));
        lanGame_.localMoveAt = ImGui::GetTime();
    }
    if (lanGame_.role == 1) {
        lanGame_.drawFrom.clear();
        lanGame_.publishedAt = -100;
    }
}

bool GuiApp::lanResign() {
    if (!lanActive()) return false;
    if (game_.outcome().over()) return true;
    if (lanGame_.role == 2) {
        lan_.sendAction("resign");
        setStatus(tr("Aufgegeben"));
        return true;
    }
    const Color loser = opposite(lanGame_.remote);
    game_.setResult({loser == Color::White ? GameResult::BlackWins : GameResult::WhiteWins, lanName_ + tr(" gibt auf")});
    view_ = -1;
    lanGame_.publishedAt = -100;
    return true;
}

bool GuiApp::lanOfferDraw() {
    if (!lanActive()) return false;
    if (game_.outcome().over()) return true;
    const std::string mine = colorChar(opposite(lanGame_.remote)), theirs = colorChar(lanGame_.remote);
    if (lanGame_.role == 2) {
        lan_.sendAction("draw", lanGame_.drawFrom == theirs ? "accept" : "offer");
        setStatus(lanGame_.drawFrom == theirs ? tr("Remis angenommen") : tr("Remis angeboten"));
        return true;
    }
    if (lanGame_.drawFrom == theirs) {
        game_.setResult({GameResult::Draw, tr("Remis vereinbart")});
        view_ = -1;
    } else {
        lanGame_.drawFrom = mine;
        setStatus(tr("Remis angeboten"));
    }
    lanGame_.publishedAt = -100;
    return true;
}

// ===========================================================================
// Stand fuer den Gast (JSON)
// ===========================================================================

std::string GuiApp::lanStateJson(bool forApp) const {
    const Position& pos = game_.position();
    const PieceRegistry& reg = pos.registry();
    const int w = pos.width(), h = pos.height();
    std::string s = "{\"gid\":" + q(lanGame_.gid) + ",\"host\":" + q(lanName_) + ",\"w\":" + std::to_string(w) +
                    ",\"h\":" + std::to_string(h) + ",\"b\":[";
    std::map<std::string, std::string> glyphs;
    for (Square sq = 0; sq < pos.squareCount(); ++sq) {
        const Piece& p = pos.at(sq);
        if (sq) s += ',';
        if (p.empty()) {
            s += "\"\"";
            continue;
        }
        const PieceType& t = reg.shown(p.type);
        const std::string sym(1, t.symbol);
        s += q(colorChar(p.color) + sym);
        if (const char* g = glyphFor(t.id)) glyphs[sym] = g;
    }
    s += "],\"g\":{";
    bool first = true;
    for (const auto& [k, v] : glyphs) {
        s += std::string(first ? "" : ",") + q(k) + ":" + q(v);
        first = false;
    }
    const Color stm = pos.sideToMove();
    const GameOutcome out = game_.outcome();
    s += "},\"turn\":\"" + colorChar(stm) + "\",\"ply\":" + std::to_string(game_.ply()) + ",\"moves\":[";
    for (int i = 0; i < game_.ply(); ++i)
        s += std::string(i ? "," : "") + q(toUci(game_.positionAt(i), game_.moves()[static_cast<size_t>(i)]));
    s += "],\"san\":[";
    for (size_t i = 0; i < game_.sanMoves().size(); ++i) s += std::string(i ? "," : "") + q(game_.sanMoves()[i]);
    s += "],\"legal\":[";
    if (!out.over() && stm == lanGame_.remote && !pick_.active) {
        bool firstMove = true;
        for (const Move& m : game_.legalMoves()) {
            const std::string promo = m.promotion != NoPieceType ? std::string(1, reg.get(m.promotion).symbol) : "";
            s += std::string(firstMove ? "" : ",") + "[" + std::to_string(m.from) + "," + std::to_string(m.to) + "," +
                 q(toUci(pos, m)) + "," + q(promo) + "]";
            firstMove = false;
        }
    }
    s += "],\"last\":[";
    if (game_.ply() > 0)
        s += std::to_string(game_.moves().back().from) + "," + std::to_string(game_.moves().back().to);
    int check = -1;
    if (pos.inCheck(stm))
        for (Square sq = 0; sq < pos.squareCount(); ++sq) {
            const Piece& p = pos.at(sq);
            if (!p.empty() && p.color == stm && reg.get(p.type).royal) check = sq;
        }
    s += "],\"check\":" + std::to_string(check);
    // Getarnte Figuren des Gastes: nur ihm zeigen, welche es sind
    s += ",\"secret\":[";
    bool firstSecret = true;
    for (Square sq = 0; sq < pos.squareCount(); ++sq) {
        const Piece& p = pos.at(sq);
        if (p.empty() || p.color != lanGame_.remote || reg.get(p.type).looksLike.empty()) continue;
        s += (firstSecret ? "" : ",") + std::to_string(sq);
        firstSecret = false;
    }
    s += "]";
    // Geheime Auswahl vor dem ersten Zug: was der Gast waehlen darf und ob er noch muss
    if (pick_.active) {
        const auto& sp = game_.variant().secretPick;
        s += ",\"pick\":{\"count\":" + std::to_string(sp.count) + ",\"need\":" + (pick_.remoteWaiting ? "true" : "false") +
             ",\"cand\":[";
        bool firstCand = true;
        if (const auto type = reg.findById(sp.piece))
            for (Square sq = 0; sq < pos.squareCount(); ++sq)
                if (pos.at(sq).type == *type && pos.at(sq).color == lanGame_.remote) {
                    s += (firstCand ? "" : ",") + std::to_string(sq);
                    firstCand = false;
                }
        s += "]}";
    }
    if (clock_.control().enabled()) {
        s += ",\"clock\":[" + std::to_string(clock_.remaining(Color::White)) + "," +
             std::to_string(clock_.remaining(Color::Black)) + "],\"run\":\"" +
             (game_.ply() > 0 && !out.over() ? colorChar(stm) : std::string()) + "\"";
    }
    s += ",\"tc\":" + q(tcString(clock_.control()));
    s += ",\"result\":" + q(resultText(out.result)) + ",\"reason\":" + q(out.reason);
    const std::string me = lanName_, them = lanGame_.peerName;
    const bool remoteWhite = lanGame_.remote == Color::White;
    s += ",\"names\":[" + q(remoteWhite ? them : me) + "," + q(remoteWhite ? me : them) + "]";
    s += ",\"draw\":" + q(lanGame_.drawFrom);
    // Startstellung: fuer den Browser getarnt (er braucht sie nicht), fuer eine Gast-App echt (sie spielt die Zuege nach)
    Position startPos = game_.startPosition();
    if (!forApp)
        for (Square sq = 0; sq < startPos.squareCount(); ++sq) {
            const Piece p = startPos.at(sq);
            if (!p.empty() && !reg.get(p.type).looksLike.empty())
                if (const auto looks = reg.findById(reg.get(p.type).looksLike)) startPos.place(sq, Piece{*looks, p.color}, true);
        }
    s += ",\"start\":" + q(toFen(startPos));
    s += ",\"plugins\":[";
    for (size_t i = 0; i < lanGame_.plugins.size(); ++i) s += std::string(i ? "," : "") + q(lanGame_.plugins[i]);
    s += "]}";
    return s;
}

// ===========================================================================
// Gast: Stand des Gastgebers uebernehmen
// ===========================================================================

void GuiApp::lanApplyRemote(const std::string& text) {
    const auto v = json::parse(text);
    if (!v || !v->isObject() || v->find("waiting")) return;
    const std::string gid = v->getString("gid", "");
    if (gid.empty()) return;

    std::vector<std::string> hostMoves;
    if (const json::Value* m = v->find("moves"); m && m->isArray())
        for (const json::Value& e : m->asArray()) hostMoves.push_back(e.isString() ? e.asString() : "");

    if (gid != lanGame_.gid) {
        // Neue Partie (erste oder Revanche): Variante mit den Plugins des Gastgebers aufbauen
        std::vector<std::string> plugins;
        if (const json::Value* p = v->find("plugins"); p && p->isArray())
            for (const json::Value& e : p->asArray())
                if (e.isString()) plugins.push_back(e.asString());
        for (const std::string& id : plugins)
            if (std::none_of(plugins_.begin(), plugins_.end(), [&](const plugins::PluginInfo& pi) { return pi.id == id; })) {
                setStatus(tr("Plugin fehlt: ") + id + tr(" – spiel über den Browser-Link mit"));
                lan_.leave();
                lanGame_ = LanGame{};
                return;
            }
        const std::vector<std::string> keepPlugins = settings_.plugins;
        settings_.plugins = plugins;
        Variant var = currentVariant();
        settings_.plugins = keepPlugins;
        var.startFen = v->getString("start", "");
        LanGame keep = lanGame_;
        const int keepProfile = selectedProfile_;
        selectedProfile_ = -1;
        lanStarting_ = true;
        startNewGame();
        lanStarting_ = false;
        selectedProfile_ = keepProfile;
        try {
            game_ = Game(var);
        } catch (const std::exception& ex) {
            setStatus(std::string(tr("Partie des Gastgebers lässt sich nicht aufbauen: ")) + ex.what());
            lan_.leave();
            lanGame_ = LanGame{};
            return;
        }
        ++generation_;
        pluginGame_ = !plugins.empty();
        const TimeControl tc = parseTc(v->getString("tc", "0+0"));
        clock_ = Clock(tc);
        lanGame_ = LanGame{};
        lanGame_.role = 2;
        lanGame_.peerName = keep.peerName;
        lanGame_.peerId = keep.peerId;
        lanGame_.gid = gid;
        lanGame_.plugins = plugins;
        lanGame_.variant = var;
        lanGame_.tc = tc;
        lanGame_.remote = v->getString("you", "b") == "w" ? Color::Black : Color::White;
        flipped_ = lanGame_.remote == Color::White;
        mode_ = Mode::Play;
        playTab_ = 1;
    }
    lanGame_.lost = false;
    // Geheime Auswahl: der Gastgeber wartet auf unsere Wahl
    if (const json::Value* pk = v->find("pick"); pk && pk->isObject() && pk->getBool("need", false)) {
        if (!pick_.active) {
            pick_ = SecretPickPhase{};
            pick_.active = true;
            pick_.queue.push_back(opposite(lanGame_.remote));
            playTab_ = 1;
            if (secretAutoPick_) {  // Tests: gleich zufaellig waehlen und schicken
                std::vector<Square> mine;
                randomSecretPick(opposite(lanGame_.remote), mine);
                std::string csv;
                for (Square q : mine) csv += (csv.empty() ? "" : ",") + std::to_string(q);
                lan_.sendAction("pick", csv);
                pick_.sent = true;
            }
        }
    } else if (pick_.active && !v->find("pick")) {
        pick_ = SecretPickPhase{};
    } else if (pick_.active && !pick_.sent) {
        pick_.sent = true;  // Gastgeber hat unsere Wahl schon
    }

    // Zuege abgleichen: fehlende nachspielen; passt etwas nicht zusammen, neu aufbauen
    std::vector<std::string> local;
    for (int i = 0; i < game_.ply(); ++i) local.push_back(toUci(game_.positionAt(i), game_.moves()[static_cast<size_t>(i)]));
    const bool localIsPrefix = local.size() <= hostMoves.size() && std::equal(local.begin(), local.end(), hostMoves.begin());
    const bool hostIsPrefix = hostMoves.size() < local.size() && std::equal(hostMoves.begin(), hostMoves.end(), local.begin());
    bool rebuild = false;
    if (localIsPrefix) {
        for (size_t i = local.size(); i < hostMoves.size() && !rebuild; ++i) {
            Position tmp = game_.position();
            const auto m = parseUciMove(tmp, hostMoves[i]);
            rebuild = !m || !commitMove(*m);
        }
        if (hostMoves.size() > local.size()) view_ = -1;
    } else if (hostIsPrefix && ImGui::GetTime() - lanGame_.localMoveAt < 4.0) {
        return;  // eigener Zug ist unterwegs – auf die Bestaetigung warten
    } else {
        rebuild = true;
    }
    if (rebuild) {
        game_ = Game(lanGame_.variant);
        clockHistory_.clear();
        thinkMs_.clear();
        for (const std::string& u : hostMoves) {
            Position tmp = game_.position();
            const auto m = parseUciMove(tmp, u);
            if (!m || !game_.play(*m)) break;
        }
        view_ = -1;
        board_.cancel();
    }

    // Uhr, Remis-Angebot, Ergebnis vom Gastgeber
    if (const json::Value* c = v->find("clock"); c && c->isArray() && c->asArray().size() == 2) {
        clock_.restore({static_cast<int>(c->asArray()[0].asNumber()), static_cast<int>(c->asArray()[1].asNumber())});
        lastTick_ = std::chrono::steady_clock::now();
    }
    lanGame_.drawFrom = v->getString("draw", "");
    if (const json::Value* n = v->find("names"); n && n->isArray() && n->asArray().size() == 2) {
        const auto& a = n->asArray()[lanGame_.remote == Color::White ? 0 : 1];
        if (a.isString() && !a.asString().empty()) lanGame_.peerName = a.asString();
    }
    const std::string res = v->getString("result", "");
    if (!res.empty() && !game_.outcome().over()) {
        const GameResult r = res == "1-0" ? GameResult::WhiteWins : res == "0-1" ? GameResult::BlackWins : GameResult::Draw;
        game_.setResult({r, v->getString("reason", "")});
        view_ = -1;
    }
}

// ===========================================================================
// Zeichnen
// ===========================================================================

void GuiApp::drawQr(ImDrawList* dl, ImVec2 at, float size, const std::string& text) {
    if (text != lanQrText_) {
        lanQr_ = net::makeQr(text);
        lanQrText_ = text;
    }
    dl->AddRectFilled(at, ImVec2(at.x + size, at.y + size), IM_COL32(255, 255, 255, 255));
    if (lanQr_.size == 0) return;
    const int total = lanQr_.size + 8;  // 4 Module Ruhezone je Seite
    const float m = size / static_cast<float>(total);
    for (int y = 0; y < lanQr_.size; ++y)
        for (int x = 0; x < lanQr_.size; ++x)
            if (lanQr_.at(x, y)) {
                const ImVec2 a(at.x + (x + 4) * m, at.y + (y + 4) * m);
                dl->AddRectFilled(a, ImVec2(a.x + m + 0.5f, a.y + m + 0.5f), IM_COL32(20, 18, 16, 255));
            }
}

void GuiApp::pageLan() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    lanLoad();
    PageFrame pf = pageHeader(tr("Mehrspieler"), tr("Zu zweit an einem Gerät oder mit Freunden im selben WLAN."), 980.0f);
    const float gap = 16 * s;
    pf.y = gameOptionsRow(pf.x0, pf.W, pf.y, lanTc_, lanColor_) + gap;
    const bool twoCols = !narrow_ && pf.W > 760 * s;
    const float colW = twoCols ? (pf.W - gap) * 0.5f : pf.W;
    float colY[2] = {pf.y, pf.y};
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();

    auto beginCard = [&](const char* id, int col) {
        ImGui::SetCursorScreenPos(ImVec2(pf.x0 + (twoCols ? col * (colW + gap) : 0), colY[twoCols ? col : 0]));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::BeginChild(id, ImVec2(colW, 0),
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    };
    auto endCard = [&](int col) {
        ImGui::EndChild();
        ImGui::PopStyleColor();
        float& y = colY[twoCols ? col : 0];
        y = ImGui::GetItemRectMax().y + gap;
        if (!twoCols) colY[1] = y;
    };
    auto title = [&](const char* glyph, const char* text) {
        ImGui::PushFont(sf, 18.0f);
        ImGui::Text("%s  %s", glyph, text);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 4 * s));
    };
    auto muted = [&](const std::string& text) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(c.textMuted, "%s", text.c_str());
        ImGui::PopTextWrapPos();
    };

    // --- Offene Einladung / laufende Partie (ganz oben, volle Breite) ----------------------
    if (lanActive()) {
        ImGui::SetCursorScreenPos(ImVec2(pf.x0, colY[0]));
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
        ImGui::BeginChild("##lancurrent", ImVec2(pf.W, 0),
                          ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
        if (lanWaitingForGuest()) {
            title(icon::qrCode, tr("Einladung offen"));
            lanInviteBlock(320 * s);
        } else {
            title(icon::play, tr("Laufende WLAN-Partie"));
            muted(tr("Gegen ") + lanGame_.peerName);
            ImGui::PushFont(theme_.strong, 0.0f);
            if (primaryButton(tr("Zur Partie"), ImVec2(-FLT_MIN, 44 * s))) {
                mode_ = Mode::Play;
                playTab_ = 1;
            }
            ImGui::PopFont();
        }
        ImGui::EndChild();
        ImGui::PopStyleColor();
        colY[0] = colY[1] = ImGui::GetItemRectMax().y + gap;
    }

    // --- Zwei Wege: am selben Geraet oder im WLAN --------------------------------------------
    if (lanView_ == 0 && !lanActive()) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ImFont* hf = theme_.heading ? theme_.heading : ImGui::GetFont();
        const bool stack = narrow_ || pf.W < 700 * s;
        const float tw = stack ? pf.W : (pf.W - gap) * 0.5f, th = stack ? 120 * s : 200 * s;
        struct Way {
            const Icon* glyph;
            const char* title;
            const char* text;
        };
        const Way ways[2] = {{&icon::people, tr("Am selben Gerät"), tr("Ihr wechselt euch am Brett ab.")},
                             {&icon::wifi, tr("Im WLAN"), tr("Jeder an seinem Gerät – mit App oder einfach im Browser.")}};
        for (int i = 0; i < 2; ++i) {
            const ImVec2 a(pf.x0 + (stack ? 0 : i * (tw + gap)), colY[0] + (stack ? i * (th + gap) : 0));
            const ImVec2 b(a.x + tw, a.y + th);
            ImGui::SetCursorScreenPos(a);
            ImGui::PushID(i);
            const bool clicked = ImGui::InvisibleButton("##way", ImVec2(tw, th));
            const bool hovered = ImGui::IsItemHovered() || ImGui::IsItemActive();
            ImGui::PopID();
            dl->AddRectFilled(ImVec2(a.x + 5 * s, a.y + 5 * s), ImVec2(b.x + 5 * s, b.y + 5 * s), Theme::u32(c.ink));
            theme_.box(dl, a, b, hovered ? c.highlight : c.surface, 2.0f);
            const ImVec4 txt = hovered ? c.highlightText : c.text;
            Theme::glyphCentered(dl, theme_.body, (stack ? 44 : 56) * s, ImVec2(a.x + (stack ? 46 : 52) * s, a.y + (stack ? th * 0.5f : 56 * s)),
                                 Theme::u32(c.accent), *ways[i].glyph);
            const float tx = stack ? a.x + 92 * s : a.x + 24 * s, ty = stack ? a.y + 24 * s : a.y + 100 * s;
            dl->AddText(hf, (stack ? 26 : 30) * s, ImVec2(tx, ty), Theme::u32(txt), ways[i].title);
            dl->AddText(ImGui::GetFont(), 15 * s, ImVec2(tx, ty + 40 * s), Theme::u32(txt, 0.8f), ways[i].text, nullptr,
                        b.x - tx - 16 * s);
            if (clicked && i == 0) {  // zu zweit: sofort los, mit Bedenkzeit von oben
                const int keepProfile = selectedProfile_, keepTc = tcPreset_;
                selectedProfile_ = -1;
                tcPreset_ = lanTc_;
                startNewGame();
                selectedProfile_ = keepProfile;
                tcPreset_ = keepTc;
                mode_ = Mode::Play;
                playTab_ = 1;
            }
            if (clicked && i == 1) {
                lanView_ = 1;
                lanEnsureStarted();  // im WLAN sichtbar werden
            }
        }
        pf.y = colY[0] + (stack ? 2 * (th + gap) : th + gap);
        pageEnd(pf);
        return;
    }

    // --- WLAN: zurueck, dein Name, Gast ohne App ----------------------------------------------
    if (!lanActive()) {
        ImGui::SetCursorScreenPos(ImVec2(pf.x0, colY[0]));
        if (ImGui::Button((std::string(icon::back) + "  " + tr("Zurück")).c_str(), ImVec2(0, 36 * s))) lanView_ = 0;
        // Name und "Name ändern": passt es nicht neben "Zurück", in eine eigene Zeile (Handy)
        const std::string nameLine = tr("Du heißt hier ") + lanName_;
        const float needW = ImGui::CalcTextSize(nameLine.c_str()).x + ImGui::CalcTextSize(tr("Name ändern")).x + 40 * s;
        if (ImGui::GetContentRegionAvail().x - ImGui::GetItemRectSize().x - 8 * s > needW)
            ImGui::SameLine();
        else
            ImGui::SetCursorScreenPos(ImVec2(pf.x0, ImGui::GetCursorScreenPos().y + 4 * s));  // eigene Zeile, buendig
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(c.textMuted, "%s", nameLine.c_str());
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, c.accent);
        if (ImGui::SmallButton(tr("Name ändern"))) mode_ = Mode::Settings;
        ImGui::PopStyleColor();
        colY[0] = colY[1] = ImGui::GetItemRectMax().y + gap;
    }
    if (!lan_.running()) lanEnsureStarted();

    // Jemand ohne App: erst hier entsteht die Einladung mit QR-Code
    if (!lanActive()) {
        beginCard("##laninvite", twoCols ? 1 : 0);
        title(icon::qrCode, tr("Jemand ohne App?"));
        muted(tr("Er scannt einen QR-Code und spielt im Browser mit – Regeln, Mods und Uhr kommen von dir."));
        ImGui::PushFont(theme_.strong, 0.0f);
        if (primaryButton((std::string(icon::qrCode) + "  " + tr("Einladen")).c_str(), ImVec2(-FLT_MIN, 44 * s)) && lan_.running()) {
            const TimePreset& p = kTimePresets[std::clamp(lanTc_, 0, kTimePresetCount - 1)];
            const TimeControl tc = TimeControl::minutes(p.minutes, p.increment);
            Color me = lanColor_ == 0 ? Color::White : lanColor_ == 1 ? Color::Black
                                                                       : (std::random_device{}() % 2 ? Color::White : Color::Black);
            lanHostGame(net::LanService::randomCode(6), net::LanService::randomCode(16), "", opposite(me), tr("Gast"), "",
                        tc, true);
            mode_ = Mode::Lan;  // QR-Code hier gross zeigen, aufs Brett geht es, sobald der Gast da ist
            pageScroll_ = 0;
        }
        ImGui::PopFont();
        endCard(twoCols ? 1 : 0);
    }

    // --- In der Naehe -------------------------------------------------------------------
    beginCard("##lanpeers", 0);
    title(icon::wifi, tr("In der Nähe"));
    const auto peers = lan_.peers();
    if (!lan_.running()) {
        muted(tr("Schalte „Im WLAN sichtbar“ ein, dann siehst du, wer in der Nähe ist."));
    } else if (peers.empty()) {
        muted(tr("Noch niemand zu sehen. Auf dem anderen Gerät ChessEngine öffnen, Mehrspieler und dann Im WLAN wählen – beide müssen im selben WLAN sein."));
    }
    static std::vector<std::string> requested;  // Freundschaftsanfrage schon gesendet (bis zum Neustart)
    for (const net::LanPeer& p : peers) {
        ImGui::PushID(p.id.c_str());
        ImGui::Separator();
        ImGui::PushFont(sf, 16.0f);
        ImGui::TextUnformatted(p.name.c_str());
        ImGui::PopFont();
        if (lanIsFriend(p.id)) {
            ImGui::SameLine();
            ImGui::TextColored(c.accent, "%s %s", static_cast<const char*>(icon::star), tr("Freund"));
        }
        if (p.busy) muted(tr("spielt gerade"));
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        ImGui::BeginDisabled(p.busy || lanActive());
        if (ImGui::Button((std::string(icon::play) + "  " + tr("Herausfordern")).c_str(), ImVec2(lanIsFriend(p.id) ? -FLT_MIN : bw, 40 * s))) {
            const TimePreset& tp = kTimePresets[std::clamp(lanTc_, 0, kTimePresetCount - 1)];
            const std::string col = lanColor_ == 0 ? "w" : lanColor_ == 1 ? "b" : "r";
            lan_.challenge(p, tcString(TimeControl::minutes(tp.minutes, tp.increment)), col);
            setStatus(tr("Herausforderung an ") + p.name + tr(" gesendet"));
        }
        ImGui::EndDisabled();
        if (!lanIsFriend(p.id)) {
            ImGui::SameLine();
            const bool sent = std::find(requested.begin(), requested.end(), p.id) != requested.end();
            ImGui::BeginDisabled(sent);
            if (ImGui::Button((std::string(icon::personAdd) + "  " + (sent ? tr("Anfrage gesendet") : tr("Als Freund"))).c_str(),
                              ImVec2(-FLT_MIN, 40 * s))) {
                lan_.sendFriendRequest(p);
                requested.push_back(p.id);
            }
            ImGui::EndDisabled();
        }
        ImGui::PopID();
    }
    if (!peers.empty()) muted(tr("Herausforderungen nutzen die Bedenkzeit und Farbe von oben."));
    endCard(0);

    // --- Freunde --------------------------------------------------------------------------
    beginCard("##lanfriends", twoCols ? 1 : 0);
    title(icon::people, tr("Freunde"));
    if (lanFriends_.empty())
        muted(tr("Noch keine Freunde. Wer in der Nähe ist, kannst du mit „Als Freund“ hinzufügen – er muss es bestätigen."));
    int removeAt = -1;
    for (size_t i = 0; i < lanFriends_.size(); ++i) {
        const LanFriend& f = lanFriends_[i];
        const bool online = std::any_of(peers.begin(), peers.end(), [&](const net::LanPeer& p) { return p.id == f.id; });
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextColored(online ? c.qBest : c.textMuted, "%s", online ? "\xE2\x97\x8F" : "\xE2\x97\x8B");
        ImGui::SameLine();
        ImGui::TextUnformatted(f.name.c_str());
        ImGui::SameLine();
        ImGui::TextColored(c.textMuted, "%s", online ? tr("online") : tr("nicht da"));
        ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 32 * s);
        if (iconButton("##rm", icon::close, tr("Entfernen"))) removeAt = static_cast<int>(i);
        ImGui::PopID();
    }
    if (removeAt >= 0) {
        lanFriends_.erase(lanFriends_.begin() + removeAt);
        lanSave();
    }
    endCard(twoCols ? 1 : 0);

    pf.y = std::max(colY[0], colY[1]);
    pageEnd(pf);
}

void GuiApp::lanInviteBlock(float maxQr) {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const std::string url = lan_.inviteUrl();
    ImGui::PushTextWrapPos(0);
    ImGui::TextUnformatted(tr("Warte auf deinen Gast … Er scannt den Code oder öffnet den Link im selben WLAN."));
    ImGui::PopTextWrapPos();
    if (url.empty()) {
        ImGui::TextColored(c.qBlunder, "%s", tr("Kein WLAN gefunden – bist du verbunden?"));
        return;
    }
    const float size = std::min(ImGui::GetContentRegionAvail().x, maxQr);
    const ImVec2 at(ImGui::GetCursorScreenPos().x + (ImGui::GetContentRegionAvail().x - size) * 0.5f,
                    ImGui::GetCursorScreenPos().y + 4 * s);
    drawQr(ImGui::GetWindowDrawList(), at, size, url);
    ImGui::Dummy(ImVec2(0, size + 10 * s));
    ImGui::PushTextWrapPos(0);
    ImGui::TextColored(c.text, "%s", url.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::Button((std::string(icon::copy) + "  " + tr("Link kopieren")).c_str(), ImVec2(-FLT_MIN, 40 * s))) {
        ImGui::SetClipboardText(url.c_str());
        setStatus(tr("Link kopiert – z. B. per Messenger schicken"));
    }
    if (ImGui::Button((std::string(icon::close) + "  " + tr("Einladung schließen")).c_str(), ImVec2(-FLT_MIN, 40 * s))) {
        lanEnd();
        mode_ = Mode::Lan;
    }
}

void GuiApp::lanGamePanel() {
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    ImFont* sf = theme_.strong ? theme_.strong : ImGui::GetFont();
    const bool over = game_.outcome().over();
    const std::string mine = colorChar(opposite(lanGame_.remote)), theirs = colorChar(lanGame_.remote);

    ImGui::PushFont(sf, 15.0f);
    ImGui::TextColored(c.accent, "%s  %s", static_cast<const char*>(icon::wifi),
                       (std::string(lanGame_.role == 1 ? tr("WLAN-Partie – du bist Gastgeber") : tr("WLAN-Partie bei ")) +
                        (lanGame_.role == 2 ? lanGame_.peerName : std::string()))
                           .c_str());
    ImGui::PopFont();

    if (lanWaitingForGuest()) {
        if (narrow_) {  // Handy: unter dem Brett ist kein Platz fuer den QR-Code – die WLAN-Seite zeigt ihn gross
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(tr("Warte auf deinen Gast …"));
            ImGui::PopTextWrapPos();
            if (primaryButton((std::string(icon::qrCode) + "  " + tr("QR-Code zeigen")).c_str(), ImVec2(-FLT_MIN, 40 * s))) {
                mode_ = Mode::Lan;
                pageScroll_ = 0;
            }
        } else {
            lanInviteBlock(230 * s);
        }
        ImGui::Separator();
        return;
    }

    // Verbindung
    if (lanGame_.role == 1) {
        const bool here = lan_.guestPresent() || !lanGame_.browserGuest;
        ImGui::TextColored(here ? c.qBest : c.qBlunder, "%s %s", here ? "\xE2\x97\x8F" : "\xE2\x97\x8B",
                           (lanGame_.peerName + (here ? tr(" ist verbunden") : tr(" antwortet gerade nicht"))).c_str());
    } else if (lanGame_.lost) {
        ImGui::TextColored(c.qBlunder, "%s", tr("Keine Verbindung zum Gastgeber – gleiches WLAN?"));
    } else if (lanGame_.gid.empty()) {
        ImGui::TextColored(c.textMuted, "%s", tr("Verbinde …"));
    }

    // Remis-Angebot des Gegners
    if (!over && lanGame_.drawFrom == theirs) {
        ImGui::PushTextWrapPos(0);
        ImGui::TextColored(c.text, "%s", (lanGame_.peerName + tr(" bietet Remis an.")).c_str());
        ImGui::PopTextWrapPos();
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (primaryButton(tr("Annehmen"), ImVec2(bw, 36 * s))) lanOfferDraw();
        ImGui::SameLine();
        if (ImGui::Button(tr("Ablehnen"), ImVec2(-FLT_MIN, 36 * s))) {
            if (lanGame_.role == 2) {
                lan_.sendAction("draw", "decline");
            } else {
                lanGame_.drawFrom.clear();
                lanGame_.publishedAt = -100;
            }
            lanGame_.drawFrom.clear();
        }
    } else if (!over && lanGame_.drawFrom == mine) {
        ImGui::TextColored(c.textMuted, "%s", tr("Remis angeboten – warte auf Antwort"));
    }

    // Nach der Partie
    if (over) {
        if (lanGame_.role == 1) {
            if (lanGame_.rematchAsked) ImGui::TextColored(c.accent, "%s", (lanGame_.peerName + tr(" möchte eine Revanche")).c_str());
            if (primaryButton((std::string(icon::refresh) + "  " + tr("Revanche (Farben getauscht)")).c_str(), ImVec2(-FLT_MIN, 40 * s)))
                lanRematch();
        } else if (!lanGame_.lost) {
            if (ImGui::Button((std::string(icon::refresh) + "  " + tr("Revanche anbieten")).c_str(), ImVec2(-FLT_MIN, 40 * s))) {
                lan_.sendAction("rematch");
                setStatus(tr("Revanche angeboten"));
            }
        }
        if (ImGui::Button(tr("WLAN-Partie verlassen"), ImVec2(-FLT_MIN, 0))) {
            lanEnd();
            mode_ = Mode::Lan;
        }
    }
    ImGui::Separator();
}

void GuiApp::drawLanInbox() {
    if (lanInbox_.empty()) return;
    const Palette& c = theme_.p();
    const float s = theme_.scale;
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const float w = std::min(vp->WorkSize.x - 24 * s, 420 * s);
    const ImVec2 pos(vp->WorkPos.x + vp->WorkSize.x - w - 12 * s, vp->WorkPos.y + (narrow_ ? 60 * s : 68 * s));
    ImGui::SetNextWindowPos(pos);
    ImGui::SetNextWindowSize(ImVec2(w, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, c.surface);
    ImGui::PushStyleColor(ImGuiCol_Border, c.ink);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f * s);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16 * s, 14 * s));
    ImGui::Begin("##laninbox", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoFocusOnAppearing);
    int done = -1;
    for (size_t i = 0; i < lanInbox_.size() && i < 3; ++i) {
        const net::LanEvent& e = lanInbox_[i];
        ImGui::PushID(static_cast<int>(i));
        if (i) ImGui::Separator();
        ImGui::PushTextWrapPos(w - 32 * s);
        ImGui::PushFont(theme_.strong, 16.0f);
        if (e.kind == net::LanEvent::Kind::FriendRequest) {
            ImGui::Text("%s  %s", static_cast<const char*>(icon::personAdd),
                        (e.name + tr(" möchte mit dir befreundet sein")).c_str());
        } else {
            ImGui::Text("%s  %s", static_cast<const char*>(icon::wifi), (e.name + tr(" fordert dich heraus")).c_str());
        }
        ImGui::PopFont();
        if (e.kind == net::LanEvent::Kind::Challenge) {
            const auto tcIt = e.args.find("tc");
            const auto colIt = e.args.find("color");
            const TimeControl tc = parseTc(tcIt == e.args.end() ? "" : tcIt->second);
            const std::string col = colIt == e.args.end() ? "r" : colIt->second;
            std::string info = (tc.enabled() ? tc.label() : std::string(tr("Ohne Uhr"))) + ", ";
            info += col == "w" ? tr("du spielst Schwarz") : col == "b" ? tr("du spielst Weiß") : tr("Farbe per Zufall");
            info += std::string(" – ") + tr("Regeln und Plugins vom Herausforderer");
            ImGui::TextColored(c.textMuted, "%s", info.c_str());
        }
        ImGui::PopTextWrapPos();
        const net::LanPeer peer{e.id, e.name, e.ip, e.port, false, 0};
        const float bw = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
        if (primaryButton(tr("Annehmen"), ImVec2(bw, 40 * s))) {
            if (e.kind == net::LanEvent::Kind::FriendRequest) {
                if (!lanIsFriend(e.id)) lanFriends_.push_back({e.id, e.name});
                lanSave();
                lan_.acceptFriend(peer);
            } else {
                lan_.answerChallenge(peer, true);
                setStatus(tr("Verbinde mit ") + e.name + " …");
            }
            done = static_cast<int>(i);
        }
        ImGui::SameLine();
        if (ImGui::Button(tr("Ablehnen"), ImVec2(-FLT_MIN, 40 * s))) {
            if (e.kind == net::LanEvent::Kind::Challenge) lan_.answerChallenge(peer, false);
            done = static_cast<int>(i);
        }
        ImGui::PopID();
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
    if (done >= 0) lanInbox_.erase(lanInbox_.begin() + done);
}

}  // namespace chess::ui
