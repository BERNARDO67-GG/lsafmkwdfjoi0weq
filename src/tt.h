#pragma once
// Tabela de transposição: guarda resultados de buscas já feitas.
// Compartilhada entre threads sem travas: cada registro guarda (chave XOR dados),
// então um registro corrompido por escrita simultânea simplesmente não confere.

#include <cstddef>
#include <vector>

#include "types.h"

enum Bound : uint8_t { BOUND_NONE = 0, BOUND_EXACT = 1, BOUND_LOWER = 2, BOUND_UPPER = 3 };

constexpr int EVAL_NONE = -32001;

struct TTData {
    Move move = MOVE_NONE;
    int score = 0;
    int eval = EVAL_NONE;
    int depth = 0;
    int bound = BOUND_NONE;
};

class TranspositionTable {
public:
    void resize(size_t mb);
    void clear();
    void new_search() { gen = (gen + 1) & 63; }
    int hashfull() const;  // ocupação em permil

    bool probe(U64 key, TTData& out) const;
    void store(U64 key, Move move, int score, int eval, int depth, int bound);
    void prefetch(U64 key) const { __builtin_prefetch(&table[key & mask]); }

private:
    struct Entry {
        U64 keyx = 0;  // chave XOR dados
        U64 data = 0;  // lance 16 | placar 16 | avaliação 16 | profundidade 8 | idade 6 + limite 2
    };
    struct Bucket {
        Entry e[2];
    };
    std::vector<Bucket> table;
    U64 mask = 0;
    uint8_t gen = 0;
};

extern TranspositionTable TT;

// Placar de mate é relativo à raiz; na tabela guardamos relativo ao nó.
inline int score_to_tt(int s, int ply) {
    return s >= MATE_BOUND ? s + ply : s <= -MATE_BOUND ? s - ply : s;
}
inline int score_from_tt(int s, int ply) {
    return s >= MATE_BOUND ? s - ply : s <= -MATE_BOUND ? s + ply : s;
}
