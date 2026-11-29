#include "net/lan.hpp"

#include "net/socket.hpp"

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>

namespace chess::net {

namespace {

const auto kStart = std::chrono::steady_clock::now();
constexpr const char* kBeaconTag = "CHESSENGINE1";

std::string field(const std::map<std::string, std::string>& q, const char* key) {
    const auto it = q.find(key);
    return it == q.end() ? std::string() : it->second;
}

std::string clip(std::string s, size_t n) {
    if (s.size() > n) s.resize(n);
    for (char& c : s)
        if (c == '\n' || c == '\r') c = ' ';
    return s;
}

// "{"a":1}" + ("you","b") -> "{"a":1,"you":"b"}"
std::string withField(const std::string& obj, const std::string& key, const std::string& value) {
    const size_t close = obj.rfind('}');
    if (close == std::string::npos) return obj;
    const bool empty = obj.find_first_not_of(" \t\r\n{", 0) == close;
    return obj.substr(0, close) + (empty ? "" : ",") + "\"" + key + "\":\"" + jsonEscape(value) + "\"}";
}

}  // namespace

struct LanService::Conn {
    SocketHandle sock;
    std::string ip, buf;
    double deadline;
};

LanService::~LanService() { stop(); }

double LanService::now() const {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - kStart).count();
}

std::string LanService::randomCode(int length) {
    static const char* alphabet = "abcdefghjkmnpqrstuvwxyz23456789";  // ohne verwechselbare Zeichen
    std::random_device rd;
    std::string s;
    for (int i = 0; i < length; ++i) s += alphabet[rd() % 31];
    return s;
}

bool LanService::start(const std::string& id, const std::string& name, const std::string& webPage) {
    if (running_) return true;
    if (!initSockets()) return false;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        id_ = id;
        name_ = clip(name, 40);
        webPage_ = webPage;
    }
    int bound = 0;
    const SocketHandle srv = listenTcp(kFirstPort, kLastPort, bound);
    if (srv == kInvalidSocket) return false;
    port_ = bound;  // der Socket bleibt offen und geht an den Server-Thread (sonst schnappt ihn sich eine zweite App)
    running_ = true;
    server_ = std::thread([this, srv] { serverLoop(srv); });
    worker_ = std::thread([this] { workerLoop(); });
    return true;
}

void LanService::stop() {
    if (!running_) return;
    running_ = false;
    jobCv_.notify_all();
    if (server_.joinable()) server_.join();
    if (worker_.joinable()) worker_.join();
}

std::vector<std::string> LanService::addresses() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return addresses_;
}

std::string LanService::inviteUrl() const {
    std::lock_guard<std::mutex> lk(mutex_);
    if (code_.empty() || addresses_.empty()) return {};
    return "http://" + addresses_.front() + ":" + std::to_string(port_) + "/?g=" + code_;
}

void LanService::setName(const std::string& name) {
    std::lock_guard<std::mutex> lk(mutex_);
    name_ = clip(name, 40);
}

std::vector<LanPeer> LanService::peers() const {
    std::lock_guard<std::mutex> lk(mutex_);
    std::vector<LanPeer> out;
    const double t = now();
    for (const auto& [id, p] : peers_)
        if (t - p.seenAt < 6.0) out.push_back(p);
    std::sort(out.begin(), out.end(), [](const LanPeer& a, const LanPeer& b) { return a.name < b.name; });
    return out;
}

std::vector<LanEvent> LanService::takeEvents() {
    std::lock_guard<std::mutex> lk(mutex_);
    std::vector<LanEvent> out;
    out.swap(events_);
    return out;
}

void LanService::push(LanEvent e) {
    std::lock_guard<std::mutex> lk(mutex_);
    events_.push_back(std::move(e));
}

// ---------------------------------------------------------------------------
// Gastgeber
// ---------------------------------------------------------------------------

void LanService::host(const std::string& code, const std::string& token, const std::string& reservedFor) {
    std::lock_guard<std::mutex> lk(mutex_);
    code_ = code;
    token_ = token;
    reservedFor_ = reservedFor;
    seatTaken_ = !reservedFor.empty();
    state_.clear();
    guestSeenAt_ = -100;
}

void LanService::stopHosting() {
    std::lock_guard<std::mutex> lk(mutex_);
    code_.clear();
    token_.clear();
    reservedFor_.clear();
    state_.clear();
    seatTaken_ = false;
}

bool LanService::hosting() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return !code_.empty();
}

bool LanService::guestPresent() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return now() - guestSeenAt_ < 5.0;
}

void LanService::publish(const std::string& stateJson, const std::string& guestColor, const std::string& appState) {
    std::lock_guard<std::mutex> lk(mutex_);
    state_ = stateJson;
    stateApp_ = appState;
    guestColor_ = guestColor;
}

// ---------------------------------------------------------------------------
// Anfragen an andere Apps
// ---------------------------------------------------------------------------

std::string LanService::selfQuery() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return "id=" + urlEncode(id_) + "&name=" + urlEncode(name_) + "&port=" + std::to_string(port_);
}

void LanService::enqueue(std::function<void()> job) {
    {
        std::lock_guard<std::mutex> lk(jobMutex_);
        jobs_.push_back(std::move(job));
    }
    jobCv_.notify_all();
}

void LanService::sendFriendRequest(const LanPeer& to) {
    const std::string q = selfQuery();
    enqueue([to, q] { httpRequest(to.ip, to.port, "POST", "/api/hello?" + q, 2000); });
}

void LanService::acceptFriend(const LanPeer& to) {
    const std::string q = selfQuery();
    enqueue([to, q] { httpRequest(to.ip, to.port, "POST", "/api/friend?" + q, 2000); });
}

void LanService::challenge(const LanPeer& to, const std::string& tc, const std::string& myColor) {
    {
        std::lock_guard<std::mutex> lk(mutex_);
        outgoingChallenges_[to.id] = {tc, myColor};
    }
    const std::string q = selfQuery() + "&tc=" + urlEncode(tc) + "&color=" + urlEncode(myColor);
    enqueue([this, to, q] {
        if (!httpRequest(to.ip, to.port, "POST", "/api/challenge?" + q, 2500)) {
            LanEvent e{LanEvent::Kind::ChallengeFailed, to.id, to.name, to.ip, to.port, {}, {}};
            push(std::move(e));
        }
    });
}

void LanService::answerChallenge(const LanPeer& from, bool accept) {
    const std::string q = selfQuery() + "&ok=" + (accept ? "1" : "0");
    enqueue([this, from, q, accept] {
        const auto body = httpRequest(from.ip, from.port, "POST", "/api/answer?" + q, 3000);
        if (!accept) return;
        // Antwort: {"g":"code","t":"token"}
        std::string code, token;
        if (body) {
            auto grab = [&](const char* key) {
                const std::string k = std::string("\"") + key + "\":\"";
                const size_t p = body->find(k);
                if (p == std::string::npos) return std::string();
                const size_t e = body->find('"', p + k.size());
                return body->substr(p + k.size(), e - p - k.size());
            };
            code = grab("g");
            token = grab("t");
        }
        if (code.empty() || token.empty()) {
            push({LanEvent::Kind::ChallengeFailed, from.id, from.name, from.ip, from.port, {}, {}});
            return;
        }
        join(from.ip, from.port, code, token);
        push({LanEvent::Kind::Joined, from.id, from.name, from.ip, from.port, {{"code", code}, {"token", token}}, {}});
    });
}

// ---------------------------------------------------------------------------
// Gast in einer fremden Partie
// ---------------------------------------------------------------------------

void LanService::join(const std::string& ip, int port, const std::string& code, const std::string& token) {
    std::lock_guard<std::mutex> lk(mutex_);
    remoteIp_ = ip;
    remotePort_ = port;
    remoteCode_ = code;
    remoteToken_ = token;
    lastRemoteState_.clear();
    remoteOkAt_ = now();
    remoteLostSent_ = false;
}

void LanService::leave() {
    std::lock_guard<std::mutex> lk(mutex_);
    remoteIp_.clear();
    remoteToken_.clear();
    remoteCode_.clear();
    lastRemoteState_.clear();
}

bool LanService::joined() const {
    std::lock_guard<std::mutex> lk(mutex_);
    return !remoteIp_.empty();
}

void LanService::sendMove(int ply, const std::string& uci) {
    std::string ip, token;
    int port = 0;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        ip = remoteIp_, token = remoteToken_, port = remotePort_;
        lastRemoteState_.clear();  // naechsten Stand auf jeden Fall melden
    }
    if (ip.empty()) return;
    const std::string path = "/api/move?t=" + urlEncode(token) + "&ply=" + std::to_string(ply) + "&m=" + urlEncode(uci);
    enqueue([ip, port, path] {
        for (int attempt = 0; attempt < 3; ++attempt)
            if (httpRequest(ip, port, "POST", path, 2000)) return;
    });
}

void LanService::sendAction(const std::string& action, const std::string& arg) {
    std::string ip, token;
    int port = 0;
    {
        std::lock_guard<std::mutex> lk(mutex_);
        ip = remoteIp_, token = remoteToken_, port = remotePort_;
    }
    if (ip.empty()) return;
    std::string path = "/api/" + action + "?t=" + urlEncode(token);
    if (!arg.empty()) path += "&a=" + urlEncode(arg);
    enqueue([ip, port, path] { httpRequest(ip, port, "POST", path, 2000); });
}

// ---------------------------------------------------------------------------
// Threads
// ---------------------------------------------------------------------------

void LanService::workerLoop() {
    double lastPoll = 0;
    while (running_) {
        std::function<void()> job;
        {
            std::unique_lock<std::mutex> lk(jobMutex_);
            jobCv_.wait_for(lk, std::chrono::milliseconds(60), [&] { return !jobs_.empty() || !running_; });
            if (!jobs_.empty()) {
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
        }
        if (job) {
            job();
            continue;
        }
        // Gast: Stand beim Gastgeber abfragen
        std::string ip, token;
        int port = 0;
        {
            std::lock_guard<std::mutex> lk(mutex_);
            ip = remoteIp_, token = remoteToken_, port = remotePort_;
        }
        if (ip.empty() || now() - lastPoll < 0.3) continue;
        lastPoll = now();
        int status = 0;
        const auto body = httpRequest(ip, port, "GET", "/api/state?full=1&t=" + urlEncode(token), 1500, &status);
        std::lock_guard<std::mutex> lk(mutex_);
        if (remoteIp_ != ip) continue;  // inzwischen verlassen
        if (body && status == 200) {
            remoteOkAt_ = now();
            remoteLostSent_ = false;
            if (*body != lastRemoteState_) {
                lastRemoteState_ = *body;
                events_.push_back({LanEvent::Kind::RemoteState, {}, {}, ip, port, {}, *body});
            }
        } else if (now() - remoteOkAt_ > 10.0 && !remoteLostSent_) {
            remoteLostSent_ = true;
            events_.push_back({LanEvent::Kind::RemoteLost, {}, {}, ip, port, {}, {}});
        }
    }
}

void LanService::handleBeacon(const std::string& data, const std::string& ip) {
    std::istringstream in(data);
    std::string tag, id, name, port, busy;
    std::getline(in, tag);
    std::getline(in, id);
    std::getline(in, name);
    std::getline(in, port);
    std::getline(in, busy);
    if (tag != kBeaconTag || id.empty()) return;
    std::lock_guard<std::mutex> lk(mutex_);
    if (id == id_) return;  // der eigene Ruf
    LanPeer& p = peers_[id];
    p.id = id;
    p.name = clip(name, 40);
    p.ip = ip;
    p.port = std::atoi(port.c_str());
    p.busy = busy == "1";
    p.seenAt = now();
}

void LanService::serverLoop(SocketHandle srv) {
    SocketHandle udp = openUdp(kBeaconPort);
    std::vector<Conn> conns;
    double lastBeacon = -10;

    while (running_) {
        const double t = now();
        // Eigene Adressen ab und zu neu bestimmen (WLAN gewechselt)
        if (t - addressesAt_ > 10.0) {
            auto addrs = localAddresses();
            std::lock_guard<std::mutex> lk(mutex_);
            addresses_ = std::move(addrs);
            addressesAt_ = t;
        }
        // Rundruf: "hier bin ich"
        if (udp != kInvalidSocket && t - lastBeacon > 1.5) {
            lastBeacon = t;
            std::string msg;
            std::vector<std::string> targets{"255.255.255.255"};
            {
                std::lock_guard<std::mutex> lk(mutex_);
                msg = std::string(kBeaconTag) + "\n" + id_ + "\n" + name_ + "\n" + std::to_string(port_) + "\n" +
                      (busy_ ? "1" : "0") + "\n";
                for (const std::string& a : addresses_) targets.push_back(broadcastFor(a));
            }
            sendUdpBroadcast(udp, kBeaconPort, msg, targets);
        }
        if (udp != kInvalidSocket)
            while (auto m = recvUdp(udp)) handleBeacon(m->first, m->second);

        // Neue Verbindungen
        if (srv != kInvalidSocket) {
            for (int i = 0; i < 16; ++i) {
                std::string ip;
                const SocketHandle c = acceptTcp(srv, ip);
                if (c == kInvalidSocket) break;
                conns.push_back({c, ip, {}, t + 5.0});
            }
        }
        // Anfragen lesen und beantworten (eine Anfrage pro Verbindung)
        for (size_t i = 0; i < conns.size();) {
            Conn& c = conns[i];
            const int n = recvSome(c.sock, c.buf, 0);
            bool bad = false;
            auto req = n >= 0 ? parseHttpRequest(c.buf, bad) : std::nullopt;
            if (req) {
                HttpResponse r;
                r.body = handle(req->method, req->path, req->query, c.ip, r.status, r.contentType);
                sendAll(c.sock, formatHttpResponse(r));
            }
            if (req || bad || n < 0 || t > c.deadline) {
                closeSocket(c.sock);
                conns.erase(conns.begin() + static_cast<std::ptrdiff_t>(i));
            } else {
                ++i;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(conns.empty() ? 25 : 2));
    }
    for (Conn& c : conns) closeSocket(c.sock);
    closeSocket(srv);
    closeSocket(udp);
}

// ---------------------------------------------------------------------------
// HTTP-Schnittstelle
// ---------------------------------------------------------------------------

std::string LanService::handle(const std::string& method, const std::string& path,
                               const std::map<std::string, std::string>& q, const std::string& peerIp, int& status,
                               std::string& contentType) {
    status = 200;
    const bool post = method == "POST";
    std::lock_guard<std::mutex> lk(mutex_);

    // Die Spielseite fuer Browser-Gaeste
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        contentType = "text/html; charset=utf-8";
        return webPage_;
    }
    if (method == "GET" && path == "/favicon.ico") {
        status = 404;
        return {};
    }
    if (method == "GET" && path == "/api/ping") return "{\"app\":\"chessengine\",\"name\":\"" + jsonEscape(name_) + "\"}";

    // --- Partie (Gastgeber) ----------------------------------------------------------
    const std::string token = field(q, "t");
    const bool isGuest = !token_.empty() && token == token_;
    if (method == "GET" && path == "/api/join") {
        if (code_.empty() || field(q, "g") != code_) {
            status = 404;
            return "{\"error\":\"gone\"}";
        }
        const std::string who = field(q, "id");
        const bool mine = reservedFor_.empty() ? !seatTaken_ : who == reservedFor_;
        if (!mine) return "{\"t\":\"\",\"watch\":true}";
        if (!seatTaken_ || reservedFor_.empty()) {
            seatTaken_ = true;
            events_.push_back({LanEvent::Kind::GuestJoined, who, field(q, "name"), peerIp, 0, {}, {}});
        }
        return "{\"t\":\"" + token_ + "\"}";
    }
    if (method == "GET" && path == "/api/state") {
        if (code_.empty()) {
            status = 404;
            return "{\"error\":\"gone\"}";
        }
        if (isGuest) guestSeenAt_ = now();
        if (state_.empty()) return "{\"waiting\":true}";
        const bool app = isGuest && field(q, "full") == "1" && !stateApp_.empty();
        return withField(app ? stateApp_ : state_, "you", isGuest ? guestColor_ : "watch");
    }
    if (post && (path == "/api/move" || path == "/api/resign" || path == "/api/draw" || path == "/api/rematch" ||
                 path == "/api/pick")) {
        if (!isGuest) {
            status = 403;
            return "{\"error\":\"not your game\"}";
        }
        guestSeenAt_ = now();
        LanEvent e{LanEvent::Kind::Move, {}, {}, peerIp, 0, q, {}};
        if (path == "/api/resign") e.kind = LanEvent::Kind::Resign;
        if (path == "/api/draw") e.kind = LanEvent::Kind::Draw;
        if (path == "/api/rematch") e.kind = LanEvent::Kind::Rematch;
        if (path == "/api/pick") e.kind = LanEvent::Kind::Pick;
        events_.push_back(std::move(e));
        return "{\"ok\":true}";
    }

    // --- Andere Apps: Freunde und Herausforderungen ------------------------------------
    const std::string id = clip(field(q, "id"), 64), name = clip(field(q, "name"), 40);
    const int port = std::atoi(field(q, "port").c_str());
    if (post && !id.empty() && id != id_) {
        if (path == "/api/hello") {
            events_.push_back({LanEvent::Kind::FriendRequest, id, name, peerIp, port, {}, {}});
            return "{\"ok\":true}";
        }
        if (path == "/api/friend") {
            events_.push_back({LanEvent::Kind::FriendAccepted, id, name, peerIp, port, {}, {}});
            return "{\"ok\":true}";
        }
        if (path == "/api/challenge") {
            events_.push_back({LanEvent::Kind::Challenge, id, name, peerIp, port,
                               {{"tc", clip(field(q, "tc"), 16)}, {"color", clip(field(q, "color"), 1)}}, {}});
            return "{\"ok\":true}";
        }
        if (path == "/api/answer") {
            const auto it = outgoingChallenges_.find(id);
            if (it == outgoingChallenges_.end()) {
                status = 404;
                return "{\"error\":\"no challenge\"}";
            }
            const auto [tc, color] = it->second;
            outgoingChallenges_.erase(it);
            if (field(q, "ok") != "1") {
                events_.push_back({LanEvent::Kind::ChallengeDeclined, id, name, peerIp, port, {}, {}});
                return "{\"ok\":true}";
            }
            // Wir werden Gastgeber: Platz sofort fuer genau diese App reservieren
            code_ = randomCode(6);
            token_ = randomCode(16);
            reservedFor_ = id;
            seatTaken_ = true;
            state_.clear();
            events_.push_back({LanEvent::Kind::ChallengeAccepted, id, name, peerIp, port,
                               {{"code", code_}, {"token", token_}, {"tc", tc}, {"color", color}}, {}});
            return "{\"g\":\"" + code_ + "\",\"t\":\"" + token_ + "\"}";
        }
    }
    status = 404;
    return "{\"error\":\"unknown\"}";
}

}  // namespace chess::net
