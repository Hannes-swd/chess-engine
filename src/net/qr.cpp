#include "net/qr.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>

// Nach ISO/IEC 18004. Aufbau wie bei den bekannten kleinen Encodern:
// Daten -> Bloecke mit Reed-Solomon-Korrektur -> verschraenkt -> im Zickzack ins Raster -> Maske -> Formatinfo.

namespace chess::net {

namespace {

// Fehlerkorrektur M, Index = Version
constexpr int kEccPerBlock[11] = {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26};
constexpr int kBlocks[11] = {-1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5};

int rawModules(int ver) {
    int r = (16 * ver + 128) * ver + 64;
    if (ver >= 2) {
        const int n = ver / 7 + 2;
        r -= (25 * n - 10) * n - 55;
        if (ver >= 7) r -= 36;
    }
    return r;
}

int dataCodewords(int ver) { return rawModules(ver) / 8 - kEccPerBlock[ver] * kBlocks[ver]; }

uint8_t gfMul(uint8_t x, uint8_t y) {
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return static_cast<uint8_t>(z);
}

std::vector<uint8_t> rsDivisor(int degree) {
    std::vector<uint8_t> r(static_cast<size_t>(degree), 0);
    r.back() = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; ++i) {
        for (size_t j = 0; j < r.size(); ++j) {
            r[j] = gfMul(r[j], root);
            if (j + 1 < r.size()) r[j] ^= r[j + 1];
        }
        root = gfMul(root, 0x02);
    }
    return r;
}

std::vector<uint8_t> rsRemainder(const std::vector<uint8_t>& data, const std::vector<uint8_t>& div) {
    std::vector<uint8_t> r(div.size(), 0);
    for (uint8_t b : data) {
        const uint8_t factor = b ^ r.front();
        r.erase(r.begin());
        r.push_back(0);
        for (size_t i = 0; i < r.size(); ++i) r[i] ^= gfMul(div[i], factor);
    }
    return r;
}

std::vector<int> alignmentPositions(int ver) {
    if (ver == 1) return {};
    const int n = ver / 7 + 2;
    const int step = (ver * 4 + n * 2 + 1) / (n * 2 - 2) * 2;
    std::vector<int> r(static_cast<size_t>(n));
    r[0] = 6;
    for (int i = n - 1, pos = ver * 4 + 10; i >= 1; --i, pos -= step) r[static_cast<size_t>(i)] = pos;
    return r;
}

struct Grid {
    int size;
    std::vector<bool> dark, fixed;
    explicit Grid(int s) : size(s), dark(static_cast<size_t>(s * s)), fixed(static_cast<size_t>(s * s)) {}
    void set(int x, int y, bool d) {
        dark[static_cast<size_t>(y * size + x)] = d;
        fixed[static_cast<size_t>(y * size + x)] = true;
    }
    bool get(int x, int y) const { return dark[static_cast<size_t>(y * size + x)]; }
    bool isFixed(int x, int y) const { return fixed[static_cast<size_t>(y * size + x)]; }
};

void drawFinder(Grid& g, int cx, int cy) {
    for (int dy = -4; dy <= 4; ++dy)
        for (int dx = -4; dx <= 4; ++dx) {
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= g.size || y >= g.size) continue;
            const int d = std::max(std::abs(dx), std::abs(dy));
            g.set(x, y, d != 2 && d != 4);
        }
}

void drawFormat(Grid& g, int mask) {
    const int data = (0 << 3) | mask;  // Fehlerkorrektur M = 00
    int rem = data;
    for (int i = 0; i < 10; ++i) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    const int bits = ((data << 10) | rem) ^ 0x5412;
    auto bit = [&](int i) { return ((bits >> i) & 1) != 0; };
    const int s = g.size;
    for (int i = 0; i <= 5; ++i) g.set(8, i, bit(i));
    g.set(8, 7, bit(6));
    g.set(8, 8, bit(7));
    g.set(7, 8, bit(8));
    for (int i = 9; i < 15; ++i) g.set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; ++i) g.set(s - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i) g.set(8, s - 15 + i, bit(i));
    g.set(8, s - 8, true);  // immer dunkel
}

void drawVersion(Grid& g, int ver) {
    if (ver < 7) return;
    int rem = ver;
    for (int i = 0; i < 12; ++i) rem = (rem << 1) ^ ((rem >> 11) * 0x1F25);
    const long bits = (static_cast<long>(ver) << 12) | rem;
    for (int i = 0; i < 18; ++i) {
        const bool b = ((bits >> i) & 1) != 0;
        const int a = g.size - 11 + i % 3, c = i / 3;
        g.set(a, c, b);
        g.set(c, a, b);
    }
}

bool maskBit(int mask, int x, int y) {
    switch (mask) {
        case 0: return (x + y) % 2 == 0;
        case 1: return y % 2 == 0;
        case 2: return x % 3 == 0;
        case 3: return (x + y) % 3 == 0;
        case 4: return (x / 3 + y / 2) % 2 == 0;
        case 5: return x * y % 2 + x * y % 3 == 0;
        case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
        default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// Vereinfachte Strafpunkte (Laeufe gleicher Farbe, 2x2-Bloecke, Hell/Dunkel-Verhaeltnis).
// Jede Maske ergibt einen gueltigen Code; die Punkte machen ihn nur leichter lesbar.
long penalty(const Grid& g) {
    long p = 0;
    const int s = g.size;
    for (int pass = 0; pass < 2; ++pass)
        for (int a = 0; a < s; ++a) {
            int run = 1;
            for (int b = 1; b < s; ++b) {
                const bool cur = pass ? g.get(a, b) : g.get(b, a);
                const bool prev = pass ? g.get(a, b - 1) : g.get(b - 1, a);
                if (cur == prev) {
                    ++run;
                    if (run == 5) p += 3;
                    else if (run > 5) p += 1;
                } else {
                    run = 1;
                }
            }
        }
    for (int y = 0; y + 1 < s; ++y)
        for (int x = 0; x + 1 < s; ++x) {
            const bool c = g.get(x, y);
            if (c == g.get(x + 1, y) && c == g.get(x, y + 1) && c == g.get(x + 1, y + 1)) p += 3;
        }
    long darkCount = 0;
    for (bool d : g.dark) darkCount += d;
    const long total = static_cast<long>(s) * s;
    p += (std::abs(darkCount * 20 - total * 10) / total) * 10;
    return p;
}

}  // namespace

QrCode makeQr(const std::string& text) {
    QrCode out;
    // Kleinste Version, in die der Text passt (Byte-Modus: 4 Bit Modus + 8/16 Bit Laenge)
    int ver = 0;
    for (int v = 1; v <= 10; ++v) {
        const int lenBits = v < 10 ? 8 : 16;
        if (4 + lenBits + static_cast<int>(text.size()) * 8 <= dataCodewords(v) * 8) {
            ver = v;
            break;
        }
    }
    if (ver == 0) return out;

    // 1) Bitstrom
    std::vector<bool> bits;
    auto append = [&](unsigned value, int n) {
        for (int i = n - 1; i >= 0; --i) bits.push_back(((value >> i) & 1) != 0);
    };
    append(0x4, 4);
    append(static_cast<unsigned>(text.size()), ver < 10 ? 8 : 16);
    for (unsigned char c : text) append(c, 8);
    const int capacity = dataCodewords(ver) * 8;
    append(0, std::min(4, capacity - static_cast<int>(bits.size())));
    append(0, (8 - static_cast<int>(bits.size()) % 8) % 8);
    for (uint8_t pad = 0xEC; static_cast<int>(bits.size()) < capacity; pad ^= 0xEC ^ 0x11) append(pad, 8);
    std::vector<uint8_t> data(bits.size() / 8, 0);
    for (size_t i = 0; i < bits.size(); ++i)
        if (bits[i]) data[i >> 3] |= static_cast<uint8_t>(1 << (7 - (i & 7)));

    // 2) Bloecke + Fehlerkorrektur, dann verschraenken
    const int numBlocks = kBlocks[ver], ecc = kEccPerBlock[ver];
    const int rawCodewords = rawModules(ver) / 8;
    const int numShort = numBlocks - rawCodewords % numBlocks;
    const int shortLen = rawCodewords / numBlocks;
    const auto div = rsDivisor(ecc);
    std::vector<std::vector<uint8_t>> blocks;
    for (int i = 0, k = 0; i < numBlocks; ++i) {
        const int len = shortLen - ecc + (i < numShort ? 0 : 1);
        std::vector<uint8_t> dat(data.begin() + k, data.begin() + k + len);
        k += len;
        const auto e = rsRemainder(dat, div);
        if (i < numShort) dat.push_back(0);  // Platzhalter, damit alle Bloecke gleich lang sind
        dat.insert(dat.end(), e.begin(), e.end());
        blocks.push_back(std::move(dat));
    }
    std::vector<uint8_t> all;
    for (size_t i = 0; i < blocks[0].size(); ++i)
        for (size_t j = 0; j < blocks.size(); ++j)
            if (i != static_cast<size_t>(shortLen - ecc) || static_cast<int>(j) >= numShort) all.push_back(blocks[j][i]);

    // 3) Raster mit Funktionsmustern
    const int size = ver * 4 + 17;
    Grid g(size);
    for (int i = 0; i < size; ++i) {
        g.set(6, i, i % 2 == 0);
        g.set(i, 6, i % 2 == 0);
    }
    drawFinder(g, 3, 3);
    drawFinder(g, size - 4, 3);
    drawFinder(g, 3, size - 4);
    const auto al = alignmentPositions(ver);
    const int na = static_cast<int>(al.size());
    for (int i = 0; i < na; ++i)
        for (int j = 0; j < na; ++j) {
            if ((i == 0 && j == 0) || (i == 0 && j == na - 1) || (i == na - 1 && j == 0)) continue;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    g.set(al[static_cast<size_t>(i)] + dx, al[static_cast<size_t>(j)] + dy,
                          std::max(std::abs(dx), std::abs(dy)) != 1);
        }
    drawFormat(g, 0);  // reserviert die Felder; echte Werte nach der Maskenwahl
    drawVersion(g, ver);

    // 4) Daten im Zickzack (zwei Spalten breit, von rechts unten nach oben und wieder hinunter)
    size_t idx = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < size; ++vert)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? size - 1 - vert : vert;
                if (g.isFixed(x, y) || idx >= all.size() * 8) continue;
                g.dark[static_cast<size_t>(y * size + x)] = ((all[idx >> 3] >> (7 - (idx & 7))) & 1) != 0;
                ++idx;
            }
    }

    // 5) Beste Maske waehlen
    int bestMask = 0;
    long bestPenalty = -1;
    Grid best = g;
    for (int mask = 0; mask < 8; ++mask) {
        Grid t = g;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (!t.isFixed(x, y) && maskBit(mask, x, y)) t.dark[static_cast<size_t>(y * size + x)] = !t.get(x, y);
        drawFormat(t, mask);
        const long p = penalty(t);
        if (bestPenalty < 0 || p < bestPenalty) {
            bestPenalty = p;
            bestMask = mask;
            best = std::move(t);
        }
    }
    (void)bestMask;
    out.size = size;
    out.modules = best.dark;
    return out;
}

}  // namespace chess::net
