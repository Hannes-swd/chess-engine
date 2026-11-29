#pragma once

// Spielen im selben WLAN – ganz ohne Server im Internet.
//
//  - Jede App, die "im WLAN sichtbar" ist, ruft alle 1,5 s per UDP-Rundruf ihren Namen in das Netz
//    (Port 47800) und hoert auf die Rufe der anderen: so entsteht die Liste "In der Naehe".
//  - Jede sichtbare App betreibt einen kleinen HTTP-Server (Port 47801 und folgende). Darueber laufen
//    Freundschaftsanfragen, Herausforderungen und die Partie selbst.
//  - Wer einlaedt oder herausfordert, ist Gastgeber: Regeln, Plugins, Uhr und Ergebnis liegen nur bei ihm.
//    Der Gast (andere App oder ein Browser) fragt den Stand ab und schickt seine Zuege.
//  - Ein Browser-Gast oeffnet einfach http://<IP>:<Port>/?g=<Code> – die Seite liefert die App selbst.
//
// Alles Netzwerk laeuft in zwei Hintergrund-Threads; die Oberflaeche holt Ereignisse mit takeEvents().

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "net/socket.hpp"

namespace chess::net {

struct LanPeer {
    std::string id, name, ip;
    int port = 0;
    bool busy = false;   // spielt gerade
    double seenAt = 0;   // Sekunden seit Programmstart
};

struct LanEvent {
    enum class Kind {
        FriendRequest,      // jemand moechte befreundet sein
        FriendAccepted,     // unsere Anfrage wurde angenommen
        Challenge,          // jemand fordert uns heraus (args: tc, color = Farbe des Herausforderers)
        ChallengeAccepted,  // unsere Herausforderung wurde angenommen: wir sind Gastgeber (args: code, token)
        ChallengeDeclined,
        ChallengeFailed,    // Antwort kam nicht an
        Joined,             // wir sind Gast einer Partie (args: code, token)
        GuestJoined,        // ein Gast hat unsere Einladung geoeffnet
        Move,               // Gast hat gezogen (args: ply, m = UCI)
        Resign,             // Gast gibt auf
        Draw,               // Gast: args a = offer / accept / decline
        Rematch,            // Gast moechte eine Revanche
        Pick,               // Gast hat seine geheimen Figuren gewaehlt (args: a = "12,13")
        RemoteState,        // neuer Stand vom Gastgeber (data = JSON)
        RemoteLost,         // Gastgeber antwortet nicht mehr
    };
    Kind kind;
    std::string id, name, ip;
    int port = 0;
    std::map<std::string, std::string> args;
    std::string data;
};

class LanService {
public:
    static constexpr int kBeaconPort = 47800;
    static constexpr int kFirstPort = 47801;
    static constexpr int kLastPort = 47830;

    LanService() = default;
    ~LanService();
    LanService(const LanService&) = delete;
    LanService& operator=(const LanService&) = delete;

    // webPage: die Spielseite fuer Browser-Gaeste (HTML)
    bool start(const std::string& id, const std::string& name, const std::string& webPage);
    void stop();
    bool running() const { return running_; }
    int port() const { return port_; }
    std::vector<std::string> addresses() const;  // eigene IPs, die beste zuerst
    std::string inviteUrl() const;               // http://IP:Port/?g=Code (leer, wenn nichts offen ist)

    void setName(const std::string& name);
    void setBusy(bool busy) { busy_ = busy; }
    std::vector<LanPeer> peers() const;  // in den letzten 6 s gehoert
    std::vector<LanEvent> takeEvents();

    // --- Gastgeber ------------------------------------------------------------------------
    // Einen Platz fuer einen Gast oeffnen. reservedFor: App-ID des herausgeforderten Freundes,
    // leer = der erste Browser, der den Link oeffnet.
    void host(const std::string& code, const std::string& token, const std::string& reservedFor);
    void stopHosting();
    bool hosting() const;
    bool guestPresent() const;  // Gast hat in den letzten 5 s nachgefragt
    // Stand der Partie fuer den Gast (JSON-Objekt); guestColor "w"/"b"
    // appState: Fassung fuer eine Gast-App (mit echter Startstellung), leer = wie stateJson
    void publish(const std::string& stateJson, const std::string& guestColor, const std::string& appState = {});

    // --- Anfragen an andere Apps (laufen im Hintergrund) ------------------------------------
    void sendFriendRequest(const LanPeer& to);
    void acceptFriend(const LanPeer& to);
    void challenge(const LanPeer& to, const std::string& tc, const std::string& myColor);
    void answerChallenge(const LanPeer& from, bool accept);  // annehmen -> Ereignis Joined

    // --- Gast in einer fremden Partie (App gegen App) -------------------------------------
    void join(const std::string& ip, int port, const std::string& code, const std::string& token);
    void leave();
    bool joined() const;
    void sendMove(int ply, const std::string& uci);
    void sendAction(const std::string& action, const std::string& arg = {});  // resign / draw / rematch

    static std::string randomCode(int length);

private:
    struct Conn;
    void serverLoop(SocketHandle listenSocket);
    void workerLoop();
    void enqueue(std::function<void()> job);
    void push(LanEvent e);
    void handleBeacon(const std::string& data, const std::string& ip);
    std::string handle(const std::string& method, const std::string& path, const std::map<std::string, std::string>& q,
                       const std::string& peerIp, int& status, std::string& contentType);
    std::string selfQuery() const;  // id, name, port fuer Anfragen an andere Apps
    double now() const;

    std::atomic<bool> running_{false};
    std::atomic<bool> busy_{false};
    int port_ = 0;
    std::string id_, name_, webPage_;
    std::thread server_, worker_;

    mutable std::mutex mutex_;
    std::map<std::string, LanPeer> peers_;
    std::vector<LanEvent> events_;
    std::vector<std::string> addresses_;
    double addressesAt_ = -100;

    // Gastgeber
    std::string code_, token_, reservedFor_, state_, stateApp_, guestColor_;
    bool seatTaken_ = false;
    double guestSeenAt_ = -100;
    std::map<std::string, std::pair<std::string, std::string>> outgoingChallenges_;  // Peer-ID -> (tc, Farbe)

    // Gast
    std::string remoteIp_, remoteCode_, remoteToken_, lastRemoteState_;
    int remotePort_ = 0;
    double remoteOkAt_ = 0;
    bool remoteLostSent_ = false;

    // Arbeits-Thread
    std::mutex jobMutex_;
    std::condition_variable jobCv_;
    std::deque<std::function<void()>> jobs_;
};

}  // namespace chess::net
