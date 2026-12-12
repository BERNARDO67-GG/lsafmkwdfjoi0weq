#pragma once
// Tabela de transposição: guarda resultados de buscas já feitas.

#include <cstddef>
#include <vector>

#include "types.h"

enum TTFlag : uint8_t { TT_NONE = 0, TT_EXACT, TT_LOWER, TT_UPPER };

struct TTEntry {
    U64 key = 0;
    Move move = MOVE_NONE;
    int16_t score = 0;
    uint8_t depth = 0;
    uint8_t flag = TT_NONE;
};

class TranspositionTable {
public:
    void resize(size_t mb);
    void clear();
    int hashfull() const;  // ocupação em permil

    TTEntry* probe(U64 key) {
        TTEntry& e = table[key & mask];
        return (e.flag != TT_NONE && e.key == key) ? &e : nullptr;
    }

    void store(U64 key, Move move, int score, int depth, int flag) {
        TTEntry& e = table[key & mask];
        if (e.key == key && depth < e.depth && flag != TT_EXACT) return;
        if (move == MOVE_NONE && e.key == key) move = e.move;
        e.key = key;
        e.move = move;
        e.score = (int16_t)score;
        e.depth = (uint8_t)(depth < 0 ? 0 : depth > 255 ? 255 : depth);
        e.flag = (uint8_t)flag;
    }

private:
    std::vector<TTEntry> table;
    U64 mask = 0;
};

extern TranspositionTable TT;

// Placar de mate é relativo à raiz; na tabela guardamos relativo ao nó.
inline int score_to_tt(int s, int ply) {
    return s >= MATE_BOUND ? s + ply : s <= -MATE_BOUND ? s - ply : s;
}
inline int score_from_tt(int s, int ply) {
    return s >= MATE_BOUND ? s - ply : s <= -MATE_BOUND ? s + ply : s;
}
