#include "framework.hpp"

#include "net/lan.hpp"
#include "net/qr.hpp"
#include "net/socket.hpp"
#include "net/update.hpp"
#include "net/web_page.hpp"

#include <chrono>
#include <thread>

using namespace chess::net;

namespace {

// Wartet bis zu `ms`, bis ein Ereignis der Art `kind` kommt.
std::optional<LanEvent> waitEvent(LanService& s, LanEvent::Kind kind, int ms = 4000) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < end) {
        for (LanEvent& e : s.takeEvents())
            if (e.kind == kind) return e;
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return std::nullopt;
}

bool finder(const QrCode& q, int x0, int y0) {
    // 7x7: dunkler Rand, heller Ring, dunkler 3x3-Kern
    for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 7; ++x) {
            const int d = std::max(std::abs(x - 3), std::abs(y - 3));
            if (q.at(x0 + x, y0 + y) != (d != 2)) return false;
        }
    return true;
}

}  // namespace

TEST_CASE(qr_code_has_correct_structure) {
    const QrCode q = makeQr("http://192.168.178.55:47801/?g=k3m9xq");
    CHECK_EQ(q.size, 29);  // 37 Zeichen -> Version 3
    CHECK(finder(q, 0, 0));
    CHECK(finder(q, q.size - 7, 0));
    CHECK(finder(q, 0, q.size - 7));
    for (int i = 8; i < q.size - 8; ++i) {  // Taktlinien
        CHECK_EQ(q.at(i, 6), i % 2 == 0);
        CHECK_EQ(q.at(6, i), i % 2 == 0);
    }
    CHECK(q.at(8, q.size - 8));  // immer dunkles Modul
    // Formatinformation steht zweimal im Code und muss uebereinstimmen
    for (int i = 0; i <= 5; ++i) CHECK_EQ(q.at(8, i), q.at(q.size - 1 - i, 8));
    CHECK_EQ(makeQr(std::string(300, 'x')).size, 0);  // zu lang
}

TEST_CASE(http_request_parsing) {
    bool bad = false;
    CHECK(!parseHttpRequest("GET / HTTP/1.1\r\nHost: x\r\n", bad));  // Kopf noch nicht vollstaendig
    const auto r = parseHttpRequest("POST /api/move?t=ab%20c&m=e2e4 HTTP/1.1\r\nContent-Length: 2\r\n\r\nhi", bad);
    CHECK(r.has_value());
    CHECK_EQ(r->method, std::string("POST"));
    CHECK_EQ(r->path, std::string("/api/move"));
    CHECK_EQ(r->query.at("t"), std::string("ab c"));
    CHECK_EQ(r->body, std::string("hi"));
    CHECK_EQ(urlDecode(urlEncode("Hänsel & Gretel")), std::string("Hänsel & Gretel"));
    CHECK_EQ(jsonEscape("a\"b\\c"), std::string("a\\\"b\\\\c"));
}

TEST_CASE(lan_host_serves_page_state_and_moves) {
    LanService host;
    CHECK(host.start("host-id", "Gastgeber", guestWebPage()));
    const int port = host.port();
    host.host("code12", "tok123", "");
    host.publish("{\"gid\":\"g1\",\"ply\":0}", "b");
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    const auto page = httpRequest("127.0.0.1", port, "GET", "/?g=code12", 2000);
    CHECK(page && page->find("<html") != std::string::npos);
    CHECK(!httpRequest("127.0.0.1", port, "GET", "/api/join?g=falsch", 2000)->empty());
    const auto join = httpRequest("127.0.0.1", port, "GET", "/api/join?g=code12", 2000);
    CHECK(join && join->find("tok123") != std::string::npos);
    CHECK(waitEvent(host, LanEvent::Kind::GuestJoined, 1000).has_value());
    // Ein zweiter Browser bekommt den Platz nicht mehr
    const auto second = httpRequest("127.0.0.1", port, "GET", "/api/join?g=code12", 2000);
    CHECK(second && second->find("watch") != std::string::npos);

    const auto state = httpRequest("127.0.0.1", port, "GET", "/api/state?t=tok123", 2000);
    CHECK(state && state->find("\"you\":\"b\"") != std::string::npos);
    const auto watcher = httpRequest("127.0.0.1", port, "GET", "/api/state?t=nope", 2000);
    CHECK(watcher && watcher->find("\"you\":\"watch\"") != std::string::npos);

    int status = 0;
    httpRequest("127.0.0.1", port, "POST", "/api/move?t=nope&ply=0&m=e7e5", 2000, &status);
    CHECK_EQ(status, 403);
    httpRequest("127.0.0.1", port, "POST", "/api/move?t=tok123&ply=0&m=e7e5", 2000, &status);
    CHECK_EQ(status, 200);
    const auto mv = waitEvent(host, LanEvent::Kind::Move, 1000);
    CHECK(mv && mv->args.at("m") == "e7e5" && mv->args.at("ply") == "0");
    host.stop();
}

TEST_CASE(lan_challenge_between_two_apps) {
    LanService a, b;
    CHECK(a.start("app-a", "Anna", guestWebPage()));
    CHECK(b.start("app-b", "Ben", guestWebPage()));
    const LanPeer peerB{"app-b", "Ben", "127.0.0.1", b.port(), false, 0};
    const LanPeer peerA{"app-a", "Anna", "127.0.0.1", a.port(), false, 0};

    // Freundschaft
    a.sendFriendRequest(peerB);
    const auto req = waitEvent(b, LanEvent::Kind::FriendRequest);
    CHECK(req && req->name == "Anna" && req->port == a.port());
    b.acceptFriend(peerA);
    CHECK(waitEvent(a, LanEvent::Kind::FriendAccepted).has_value());

    // Herausforderung: Anna spielt Weiss, 5+0
    a.challenge(peerB, "300000+0", "w");
    const auto ch = waitEvent(b, LanEvent::Kind::Challenge);
    CHECK(ch && ch->args.at("tc") == "300000+0" && ch->args.at("color") == "w");
    b.answerChallenge(peerA, true);
    const auto acc = waitEvent(a, LanEvent::Kind::ChallengeAccepted);
    CHECK(acc.has_value());
    const auto joined = waitEvent(b, LanEvent::Kind::Joined);
    CHECK(joined.has_value());
    if (acc && joined) CHECK_EQ(acc->args.at("token"), joined->args.at("token"));
    CHECK(b.joined());

    // Anna veroeffentlicht den Stand, Ben bekommt ihn; Bens Zug kommt bei Anna an
    a.publish("{\"gid\":\"x-1\",\"ply\":1}", "b");
    const auto st = waitEvent(b, LanEvent::Kind::RemoteState);
    CHECK(st && st->data.find("\"you\":\"b\"") != std::string::npos);
    b.sendMove(1, "e7e5");
    const auto mv = waitEvent(a, LanEvent::Kind::Move);
    CHECK(mv && mv->args.at("m") == "e7e5");

    // Ablehnen geht auch
    a.challenge(peerB, "0+0", "r");
    CHECK(waitEvent(b, LanEvent::Kind::Challenge).has_value());
    b.answerChallenge(peerA, false);
    CHECK(waitEvent(a, LanEvent::Kind::ChallengeDeclined).has_value());
    a.stop();
    b.stop();
}

TEST_CASE(lan_apps_find_each_other_by_broadcast) {
    LanService a, b;
    CHECK(a.start("find-a", "Anna", ""));
    CHECK(b.start("find-b", "Ben", ""));
    bool seen = false;
    for (int i = 0; i < 80 && !seen; ++i) {  // Rundruf alle 1,5 s
        for (const LanPeer& p : a.peers()) seen = seen || p.id == "find-b";
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!seen) std::cout << "  (Hinweis: kein Rundruf empfangen – Firewall oder kein Netzwerk)\n";
    CHECK(seen || localAddresses().empty());
    a.stop();
    b.stop();
}

TEST_CASE(update_versions_compare) {
    CHECK(compareVersions("1.0.0", "1.0.0") == 0);
    CHECK(compareVersions("v1.2", "1.2.0") == 0);
    CHECK(compareVersions("1.10.0", "1.9.3") > 0);
    CHECK(compareVersions("1.0.0", "1.0.1") < 0);
    CHECK(compareVersions("2.0.0-beta", "2.0.0") < 0);
    CHECK(compareVersions("v2.0.0", "1.99.99") > 0);
}

TEST_CASE(update_release_parsing_and_asset_choice) {
    const std::string json = R"({
        "tag_name": "v1.1.0", "name": "Version 1.1", "html_url": "https://github.com/x/y/releases/tag/v1.1.0",
        "prerelease": false, "body": "## Neu\r\n- **Sammlungen**\r\n- Selbstanalyse\r\n",
        "assets": [
            {"name": "ChessEngine-android.apk", "size": 90000000, "browser_download_url": "https://github.com/x/y/releases/download/v1.1.0/ChessEngine-android.apk"},
            {"name": "ChessEngine-1.1.0-win64.zip", "size": 9000000, "browser_download_url": "https://github.com/x/y/releases/download/v1.1.0/ChessEngine-1.1.0-win64.zip"},
            {"name": "evil.zip", "size": 1, "browser_download_url": "http://not-https.example/evil.zip"}
        ]})";
    std::string err;
    const auto r = parseRelease(json, &err);
    CHECK(r.has_value());
    CHECK(r->version == "1.1.0");
    CHECK(r->assets.size() == 2);  // nur https-Links
    const ReleaseAsset* win = pickAsset(*r, UpdatePlatform::Windows);
    const ReleaseAsset* apk = pickAsset(*r, UpdatePlatform::Android);
    CHECK(win && win->name == "ChessEngine-1.1.0-win64.zip");
    CHECK(apk && apk->name == "ChessEngine-android.apk");
    CHECK(plainNotes(r->notes, 200) == "Neu\n• Sammlungen\n• Selbstanalyse");
    CHECK(!parseRelease(R"({"message": "Not Found"})", &err).has_value());
    CHECK(err == "Not Found");
}
