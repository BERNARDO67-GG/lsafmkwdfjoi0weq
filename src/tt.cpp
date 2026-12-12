#include "tt.h"

#include <algorithm>

TranspositionTable TT;

void TranspositionTable::resize(size_t mb) {
    if (mb < 1) mb = 1;
    size_t entries = mb * 1024 * 1024 / sizeof(TTEntry);
    size_t size = 1;
    while (size * 2 <= entries) size *= 2;  // potência de 2 para indexar com máscara
    table.assign(size, TTEntry());
    mask = size - 1;
}

void TranspositionTable::clear() { std::fill(table.begin(), table.end(), TTEntry()); }

int TranspositionTable::hashfull() const {
    int used = 0;
    for (size_t i = 0; i < 1000 && i < table.size(); i++)
        if (table[i].flag != TT_NONE) used++;
    return used;
}
