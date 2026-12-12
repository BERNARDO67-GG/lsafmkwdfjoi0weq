#include "tt.h"

#include <algorithm>

TranspositionTable TT;

namespace {

inline U64 pack(Move move, int score, int eval, int depth, int genBound) {
    return U64(move) | (U64(uint16_t(int16_t(score))) << 16) | (U64(uint16_t(int16_t(eval))) << 32) |
           (U64(uint8_t(depth)) << 48) | (U64(uint8_t(genBound)) << 56);
}

}  // namespace

void TranspositionTable::resize(size_t mb) {
    if (mb < 1) mb = 1;
    const size_t buckets = mb * 1024 * 1024 / sizeof(Bucket);
    size_t size = 1;
    while (size * 2 <= buckets) size *= 2;  // potência de 2 para indexar com máscara
    table.assign(size, Bucket());
    mask = size - 1;
}

void TranspositionTable::clear() {
    std::fill(table.begin(), table.end(), Bucket());
    gen = 0;
}

bool TranspositionTable::probe(U64 key, TTData& out) const {
    const Bucket& b = table[key & mask];
    for (const Entry& e : b.e) {
        const U64 d = e.data;
        if ((e.keyx ^ d) != key || d == 0) continue;
        out.move = Move(d & 0xFFFF);
        out.score = int16_t((d >> 16) & 0xFFFF);
        out.eval = int16_t((d >> 32) & 0xFFFF);
        out.depth = int((d >> 48) & 0xFF);
        out.bound = int((d >> 56) & 3);
        return true;
    }
    return false;
}

void TranspositionTable::store(U64 key, Move move, int score, int eval, int depth, int bound) {
    Bucket& b = table[key & mask];
    depth = std::clamp(depth, 0, 255);

    // Prefere o registro da mesma posição; senão substitui o menos valioso
    // (mais raso e de buscas mais antigas).
    Entry* target = nullptr;
    for (Entry& e : b.e) {
        if ((e.keyx ^ e.data) == key && e.data) {
            target = &e;
            break;
        }
    }
    if (target) {
        const U64 d = target->data;
        const int oldDepth = int((d >> 48) & 0xFF);
        if (move == MOVE_NONE) move = Move(d & 0xFFFF);
        if (bound != BOUND_EXACT && depth + 3 < oldDepth && ((d >> 58) & 63) == gen) return;
    } else {
        auto worth = [this](const Entry& e) {
            const int age = (gen - int((e.data >> 58) & 63)) & 63;
            return int((e.data >> 48) & 0xFF) - 8 * age;
        };
        target = worth(b.e[0]) <= worth(b.e[1]) ? &b.e[0] : &b.e[1];
    }
    const U64 d = pack(move, score, eval, depth, (gen << 2) | bound);
    target->data = d;
    target->keyx = key ^ d;
}

int TranspositionTable::hashfull() const {
    int used = 0;
    const size_t n = std::min<size_t>(500, table.size());
    for (size_t i = 0; i < n; i++)
        for (const Entry& e : table[i].e)
            if (e.data && ((e.data >> 58) & 63) == gen) used++;
    return int(used * 1000 / (n * 2));
}
