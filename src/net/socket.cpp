#include "net/socket.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cerrno>
#endif

namespace chess::net {

#ifdef _WIN32
const SocketHandle kInvalidSocket = static_cast<SocketHandle>(INVALID_SOCKET);
using sock_t = SOCKET;
static int lastError() { return WSAGetLastError(); }
static bool wouldBlock(int e) { return e == WSAEWOULDBLOCK || e == WSAEINPROGRESS; }
#else
const SocketHandle kInvalidSocket = -1;
using sock_t = int;
static int lastError() { return errno; }
static bool wouldBlock(int e) { return e == EWOULDBLOCK || e == EAGAIN || e == EINPROGRESS; }
#endif

static sock_t raw(SocketHandle s) { return static_cast<sock_t>(s); }

bool initSockets() {
#ifdef _WIN32
    static bool done = false, ok = false;
    if (!done) {
        WSADATA d;
        ok = WSAStartup(MAKEWORD(2, 2), &d) == 0;
        done = true;
    }
    return ok;
#else
    return true;
#endif
}

void closeSocket(SocketHandle s) {
    if (s == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(raw(s));
#else
    ::close(raw(s));
#endif
}

bool setNonBlocking(SocketHandle s, bool on) {
#ifdef _WIN32
    u_long mode = on ? 1 : 0;
    return ioctlsocket(raw(s), FIONBIO, &mode) == 0;
#else
    const int flags = fcntl(raw(s), F_GETFL, 0);
    if (flags < 0) return false;
    return fcntl(raw(s), F_SETFL, on ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK)) == 0;
#endif
}

static bool waitFor(SocketHandle s, bool write, int timeoutMs) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(raw(s), &set);
    timeval tv{timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    const int n = select(static_cast<int>(raw(s)) + 1, write ? nullptr : &set, write ? &set : nullptr, nullptr, &tv);
    return n > 0;
}

SocketHandle listenTcp(int firstPort, int lastPort, int& boundPort) {
    if (!initSockets()) return kInvalidSocket;
    for (int port = firstPort; port <= lastPort; ++port) {
        sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == raw(kInvalidSocket)) return kInvalidSocket;
#ifndef _WIN32
        int yes = 1;  // POSIX: nach einem Neustart sofort wieder binden duerfen
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
#endif
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_ANY);
        a.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0 && listen(s, 16) == 0) {
            setNonBlocking(static_cast<SocketHandle>(s), true);
            boundPort = port;
            return static_cast<SocketHandle>(s);
        }
        closeSocket(static_cast<SocketHandle>(s));
    }
    return kInvalidSocket;
}

SocketHandle acceptTcp(SocketHandle server, std::string& peerIp) {
    sockaddr_in a{};
#ifdef _WIN32
    int len = sizeof(a);
#else
    socklen_t len = sizeof(a);
#endif
    sock_t c = accept(raw(server), reinterpret_cast<sockaddr*>(&a), &len);
    if (c == raw(kInvalidSocket)) return kInvalidSocket;
    char buf[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &a.sin_addr, buf, sizeof(buf));
    peerIp = buf;
    setNonBlocking(static_cast<SocketHandle>(c), true);
    return static_cast<SocketHandle>(c);
}

SocketHandle connectTcp(const std::string& ip, int port, int timeoutMs) {
    if (!initSockets()) return kInvalidSocket;
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(static_cast<uint16_t>(port));
    if (inet_pton(AF_INET, ip.c_str(), &a.sin_addr) != 1) return kInvalidSocket;
    sock_t s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == raw(kInvalidSocket)) return kInvalidSocket;
    const SocketHandle h = static_cast<SocketHandle>(s);
    setNonBlocking(h, true);
    if (connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        if (!wouldBlock(lastError()) || !waitFor(h, true, timeoutMs)) {
            closeSocket(h);
            return kInvalidSocket;
        }
        int err = 0;
#ifdef _WIN32
        int len = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&err), &len);
#else
        socklen_t len = sizeof(err);
        getsockopt(s, SOL_SOCKET, SO_ERROR, &err, &len);
#endif
        if (err != 0) {
            closeSocket(h);
            return kInvalidSocket;
        }
    }
    return h;
}

bool sendAll(SocketHandle s, const std::string& data) {
    size_t done = 0;
    int idle = 0;
    while (done < data.size()) {
#ifdef _WIN32
        const int n = send(raw(s), data.data() + done, static_cast<int>(data.size() - done), 0);
#else
        const ssize_t n = ::send(raw(s), data.data() + done, data.size() - done, MSG_NOSIGNAL);
#endif
        if (n > 0) {
            done += static_cast<size_t>(n);
            idle = 0;
            continue;
        }
        if (n < 0 && wouldBlock(lastError()) && idle++ < 50) {
            waitFor(s, true, 100);
            continue;
        }
        return false;
    }
    return true;
}

int recvSome(SocketHandle s, std::string& into, int timeoutMs) {
    if (timeoutMs > 0 && !waitFor(s, false, timeoutMs)) return 0;
    char buf[8192];
#ifdef _WIN32
    const int n = recv(raw(s), buf, sizeof(buf), 0);
#else
    const ssize_t n = ::recv(raw(s), buf, sizeof(buf), 0);
#endif
    if (n > 0) {
        into.append(buf, static_cast<size_t>(n));
        return static_cast<int>(n);
    }
    if (n < 0 && wouldBlock(lastError())) return 0;
    return -1;  // geschlossen oder Fehler
}

SocketHandle openUdp(int port) {
    if (!initSockets()) return kInvalidSocket;
    sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == raw(kInvalidSocket)) return kInvalidSocket;
    int yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&yes), sizeof(yes));
#ifdef SO_REUSEPORT
    setsockopt(s, SOL_SOCKET, SO_REUSEPORT, reinterpret_cast<const char*>(&yes), sizeof(yes));
#endif
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&yes), sizeof(yes));
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) != 0) {
        closeSocket(static_cast<SocketHandle>(s));
        return kInvalidSocket;
    }
    setNonBlocking(static_cast<SocketHandle>(s), true);
    return static_cast<SocketHandle>(s);
}

bool sendUdpBroadcast(SocketHandle s, int port, const std::string& data, const std::vector<std::string>& targets) {
    bool any = false;
    for (const std::string& t : targets) {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_port = htons(static_cast<uint16_t>(port));
        if (inet_pton(AF_INET, t.c_str(), &a.sin_addr) != 1) continue;
        const auto n = sendto(raw(s), data.data(), static_cast<int>(data.size()), 0, reinterpret_cast<sockaddr*>(&a),
                              sizeof(a));
        any = any || n > 0;
    }
    return any;
}

std::optional<std::pair<std::string, std::string>> recvUdp(SocketHandle s) {
    char buf[2048];
    sockaddr_in a{};
#ifdef _WIN32
    int len = sizeof(a);
#else
    socklen_t len = sizeof(a);
#endif
    const auto n = recvfrom(raw(s), buf, sizeof(buf), 0, reinterpret_cast<sockaddr*>(&a), &len);
    if (n <= 0) return std::nullopt;
    char ip[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &a.sin_addr, ip, sizeof(ip));
    return std::make_pair(std::string(buf, static_cast<size_t>(n)), std::string(ip));
}

static bool isPrivate(const std::string& ip) {
    return ip.rfind("192.168.", 0) == 0 || ip.rfind("10.", 0) == 0 ||
           (ip.rfind("172.", 0) == 0 && [&] {
               const int b = std::atoi(ip.c_str() + 4);
               return b >= 16 && b <= 31;
           }());
}

std::vector<std::string> localAddresses() {
    initSockets();
    std::vector<std::string> out;
    // 1) Die Adresse, ueber die der Rechner ins Netz geht (UDP-"connect" sendet nichts)
    {
        sock_t s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s != raw(kInvalidSocket)) {
            sockaddr_in a{};
            a.sin_family = AF_INET;
            a.sin_port = htons(53);
            inet_pton(AF_INET, "192.168.1.1", &a.sin_addr);  // irgendeine Adresse im Heimnetz-Bereich
            if (connect(s, reinterpret_cast<sockaddr*>(&a), sizeof(a)) == 0) {
                sockaddr_in me{};
#ifdef _WIN32
                int len = sizeof(me);
#else
                socklen_t len = sizeof(me);
#endif
                if (getsockname(s, reinterpret_cast<sockaddr*>(&me), &len) == 0) {
                    char buf[INET_ADDRSTRLEN] = {};
                    inet_ntop(AF_INET, &me.sin_addr, buf, sizeof(buf));
                    if (std::string(buf) != "0.0.0.0" && std::string(buf).rfind("127.", 0) != 0) out.push_back(buf);
                }
            }
            closeSocket(static_cast<SocketHandle>(s));
        }
    }
    // 2) Alle Netzwerkkarten
#ifdef _WIN32
    ULONG size = 15000;
    std::vector<unsigned char> mem(size);
    auto* list = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(mem.data());
    if (GetAdaptersAddresses(AF_INET, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER,
                             nullptr, list, &size) == NO_ERROR) {
        for (auto* ad = list; ad; ad = ad->Next) {
            if (ad->OperStatus != IfOperStatusUp || ad->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
            for (auto* u = ad->FirstUnicastAddress; u; u = u->Next) {
                char buf[INET_ADDRSTRLEN] = {};
                inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(u->Address.lpSockaddr)->sin_addr, buf, sizeof(buf));
                out.push_back(buf);
            }
        }
    }
#else
    ifaddrs* ifs = nullptr;
    if (getifaddrs(&ifs) == 0) {
        for (ifaddrs* i = ifs; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK) ||
                !(i->ifa_flags & IFF_UP))
                continue;
            char buf[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(i->ifa_addr)->sin_addr, buf, sizeof(buf));
            out.push_back(buf);
        }
        freeifaddrs(ifs);
    }
#endif
    // Doppelte und Link-lokale raus; Heimnetz-Adressen nach vorne
    std::vector<std::string> uniq;
    for (const std::string& ip : out)
        if (ip.rfind("127.", 0) != 0 && ip.rfind("169.254.", 0) != 0 &&
            std::find(uniq.begin(), uniq.end(), ip) == uniq.end())
            uniq.push_back(ip);
    std::stable_partition(uniq.begin(), uniq.end(), isPrivate);
    return uniq;
}

std::string broadcastFor(const std::string& ip) {
    const size_t dot = ip.rfind('.');
    return dot == std::string::npos ? "255.255.255.255" : ip.substr(0, dot) + ".255";
}

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out += ' ';
        } else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
                   std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
            out += static_cast<char>(std::stoi(s.substr(i + 1, 2), nullptr, 16));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

std::string jsonEscape(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

static std::map<std::string, std::string> parseQuery(const std::string& q) {
    std::map<std::string, std::string> out;
    size_t start = 0;
    while (start < q.size()) {
        size_t amp = q.find('&', start);
        if (amp == std::string::npos) amp = q.size();
        const std::string part = q.substr(start, amp - start);
        const size_t eq = part.find('=');
        if (eq == std::string::npos)
            out[urlDecode(part)] = "";
        else
            out[urlDecode(part.substr(0, eq))] = urlDecode(part.substr(eq + 1));
        start = amp + 1;
    }
    return out;
}

std::optional<HttpRequest> parseHttpRequest(const std::string& raw, bool& bad) {
    bad = false;
    const size_t end = raw.find("\r\n\r\n");
    if (end == std::string::npos) {
        bad = raw.size() > 16384;  // kein Kopf nach 16 KB: Unsinn
        return std::nullopt;
    }
    HttpRequest r;
    const size_t lineEnd = raw.find("\r\n");
    const std::string first = raw.substr(0, lineEnd);
    const size_t sp1 = first.find(' '), sp2 = first.rfind(' ');
    if (sp1 == std::string::npos || sp2 <= sp1) {
        bad = true;
        return std::nullopt;
    }
    r.method = first.substr(0, sp1);
    const std::string target = first.substr(sp1 + 1, sp2 - sp1 - 1);
    const size_t qm = target.find('?');
    r.path = target.substr(0, qm);
    if (qm != std::string::npos) r.query = parseQuery(target.substr(qm + 1));

    size_t contentLength = 0;
    size_t pos = lineEnd + 2;
    while (pos < end) {
        size_t e = raw.find("\r\n", pos);
        if (e == std::string::npos || e > end) e = end;
        std::string line = raw.substr(pos, e - pos);
        std::string lower = line;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.rfind("content-length:", 0) == 0) contentLength = static_cast<size_t>(std::atol(line.c_str() + 15));
        pos = e + 2;
    }
    if (contentLength > 65536) {
        bad = true;
        return std::nullopt;
    }
    if (raw.size() < end + 4 + contentLength) return std::nullopt;
    r.body = raw.substr(end + 4, contentLength);
    return r;
}

std::string formatHttpResponse(const HttpResponse& r) {
    const char* text = r.status == 200 ? "OK" : r.status == 404 ? "Not Found" : r.status == 403 ? "Forbidden"
                                                                                                 : "Bad Request";
    std::string out = "HTTP/1.1 " + std::to_string(r.status) + " " + text + "\r\n";
    out += "Content-Type: " + r.contentType + "\r\n";
    out += "Content-Length: " + std::to_string(r.body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\nConnection: close\r\n\r\n";
    out += r.body;
    return out;
}

std::optional<std::string> httpRequest(const std::string& ip, int port, const std::string& method,
                                       const std::string& pathAndQuery, int timeoutMs, int* status) {
    const SocketHandle s = connectTcp(ip, port, timeoutMs);
    if (s == kInvalidSocket) return std::nullopt;
    const std::string req = method + " " + pathAndQuery + " HTTP/1.1\r\nHost: " + ip + "\r\nContent-Length: 0\r\n" +
                            "Connection: close\r\n\r\n";
    if (!sendAll(s, req)) {
        closeSocket(s);
        return std::nullopt;
    }
    std::string buf;
    int waited = 0;
    while (waited < timeoutMs) {
        const int n = recvSome(s, buf, 100);
        if (n < 0) break;  // Server hat geschlossen: fertig
        if (n == 0) waited += 100;
    }
    closeSocket(s);
    const size_t end = buf.find("\r\n\r\n");
    if (end == std::string::npos || buf.rfind("HTTP/1.", 0) != 0) return std::nullopt;
    if (status) *status = std::atoi(buf.c_str() + 9);
    return buf.substr(end + 4);
}

}  // namespace chess::net
