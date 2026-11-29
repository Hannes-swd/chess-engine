#pragma once

// Duenne, plattformunabhaengige Huelle um Sockets (Windows: Winsock, sonst POSIX).
// Nur was das Spielen im WLAN braucht: TCP-Server/-Client mit Zeitlimit, UDP-Rundruf, eigene IP.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace chess::net {

#ifdef _WIN32
using SocketHandle = std::uintptr_t;
#else
using SocketHandle = int;
#endif
extern const SocketHandle kInvalidSocket;

// Einmal pro Programm (Windows: WSAStartup). Mehrfacher Aufruf ist harmlos.
bool initSockets();

void closeSocket(SocketHandle s);
bool setNonBlocking(SocketHandle s, bool on);

// TCP-Server auf allen Adressen; nimmt den ersten freien Port aus [firstPort, lastPort].
SocketHandle listenTcp(int firstPort, int lastPort, int& boundPort);
// Wartet hoechstens timeoutMs auf eine neue Verbindung; liefert kInvalidSocket, wenn keine kam.
SocketHandle acceptTcp(SocketHandle server, std::string& peerIp);
// Verbindet mit Zeitlimit (nicht blockierend + select).
SocketHandle connectTcp(const std::string& ip, int port, int timeoutMs);
bool sendAll(SocketHandle s, const std::string& data);
// Liest, was da ist (bis timeoutMs). -1 Fehler/geschlossen, 0 nichts, sonst Anzahl Bytes.
int recvSome(SocketHandle s, std::string& into, int timeoutMs);

// UDP: Socket zum Empfangen auf `port` (mehrere Programme duerfen denselben Port nutzen) und Senden an alle.
SocketHandle openUdp(int port);
bool sendUdpBroadcast(SocketHandle s, int port, const std::string& data, const std::vector<std::string>& targets);
// Liefert eine empfangene Nachricht (nicht blockierend).
std::optional<std::pair<std::string, std::string>> recvUdp(SocketHandle s);  // (Daten, Absender-IP)

// Eigene IPv4-Adressen im lokalen Netz (ohne 127.x), die "beste" zuerst.
std::vector<std::string> localAddresses();
// Rundruf-Adresse eines /24-Netzes: 192.168.178.55 -> 192.168.178.255
std::string broadcastFor(const std::string& ip);

// ---------------------------------------------------------------------------
// Minimales HTTP/1.1 (eine Anfrage pro Verbindung)
// ---------------------------------------------------------------------------
struct HttpRequest {
    std::string method, path;                 // path ohne Query, z. B. "/api/state"
    std::map<std::string, std::string> query;  // ?a=1&b=2 (URL-dekodiert)
    std::string body;
    std::string peerIp;
};
struct HttpResponse {
    int status = 200;
    std::string contentType = "application/json; charset=utf-8";
    std::string body;
};

// Zerlegt eine vollstaendige Anfrage; nullopt = noch nicht vollstaendig. `bad` = kaputt.
std::optional<HttpRequest> parseHttpRequest(const std::string& raw, bool& bad);
std::string formatHttpResponse(const HttpResponse& r);

// Blockierender Client (fuer Hintergrund-Threads). Liefert den Antworttext oder nullopt.
std::optional<std::string> httpRequest(const std::string& ip, int port, const std::string& method,
                                       const std::string& pathAndQuery, int timeoutMs, int* status = nullptr);

std::string urlEncode(const std::string& s);
std::string urlDecode(const std::string& s);
std::string jsonEscape(const std::string& s);  // ohne Anfuehrungszeichen aussen

}  // namespace chess::net
