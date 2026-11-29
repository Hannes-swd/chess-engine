#pragma once

// Kleiner QR-Code-Erzeuger (Byte-Modus, Fehlerkorrektur M, Versionen 1-10 = bis 213 Zeichen).
// Reicht fuer Einladungslinks wie http://192.168.178.55:47801/?g=k3m9xq.

#include <string>
#include <vector>

namespace chess::net {

struct QrCode {
    int size = 0;                 // Module pro Seite (21, 25, ...); 0 = Text zu lang
    std::vector<bool> modules;    // size*size, true = dunkel; Zeile fuer Zeile
    bool at(int x, int y) const { return modules[static_cast<size_t>(y * size + x)]; }
};

QrCode makeQr(const std::string& text);

}  // namespace chess::net
